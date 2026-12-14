use std::fs::{self, File};
use std::io;
use std::path::{Path, PathBuf};

use anyhow::{bail, Context, Result};
use zip::ZipArchive;

use crate::detect::detect_game;
use crate::github::{download_to_cache, is_cancelled, report_progress, reset_cancel};
use crate::ini::{
    load_overlay_profile, merge_ini_lossless, parse_ini_entries, save_overlay_profile, scan_mods,
    write_hidden_rules_ini,
};
use crate::models::{CacheFileEntry, CacheInfo, DeployRequest, GameConfigDto, IniEntry, OverlayProfile, UninstallRequest};

const THREEDMIGOTO_RELEASE_ZIP: &str =
    "https://github.com/bo3b/3Dmigoto/releases/download/1.3.16/3Dmigoto-1.3.16.zip";
const SHADERTOGGLER_X64_ZIP_URL: &str =
    "https://github.com/FransBouma/ShaderToggler/releases/download/1.2.2/ShaderToggler_v122.zip";
const SHADERTOGGLER_X86_ZIP_URL: &str =
    "https://github.com/FransBouma/ShaderToggler/releases/download/1.2.2/ShaderToggler_x86_101.zip";

fn extract_shadertoggler_zip(zip_path: &Path, target_dir: &Path) -> Result<String> {
    let f = File::open(zip_path).context("无法打开 ShaderToggler 压缩包")?;
    let mut archive = ZipArchive::new(f)?;
    let mut extracted_addon = String::new();
    for i in 0..archive.len() {
        let mut entry = archive.by_index(i)?;
        if entry.is_dir() { continue; }
        let file_name = Path::new(entry.name())
            .file_name()
            .map(|n| n.to_string_lossy().to_string())
            .unwrap_or_default();
        let lower = file_name.to_ascii_lowercase();
        if lower.ends_with(".addon64") || lower.ends_with(".addon32") || lower.ends_with(".addon") {
            let out_path = target_dir.join(&file_name);
            let mut out = File::create(&out_path)?;
            io::copy(&mut entry, &mut out)?;
            extracted_addon = file_name;
        }
    }
    if extracted_addon.is_empty() {
        bail!("ShaderToggler 压缩包中未找到 .addon 插件文件");
    }
    Ok(extracted_addon)
}

fn extract_3dmigoto_arch(zip_path: &Path, target_dir: &Path, is_x86: bool) -> Result<()> {
    let f = File::open(zip_path).context("无法打开 3Dmigoto 压缩包")?;
    let mut archive = ZipArchive::new(f)?;
    let prefix = if is_x86 { "x32/" } else { "x64/" };
    let total = archive.len() as u64;

    for i in 0..archive.len() {
        if is_cancelled() {
            bail!("用户已取消解压");
        }
        let mut entry = archive.by_index(i)?;
        let name = entry.name().replace('\\', "/");
        if !name.starts_with(prefix) || entry.is_dir() {
            continue;
        }
        let rel = &name[prefix.len()..];
        if rel.is_empty() {
            continue;
        }
        // Preserve existing d3dx.ini if present (we merge losslessly right after)
        if rel.eq_ignore_ascii_case("d3dx.ini") && target_dir.join("d3dx.ini").exists() {
            continue;
        }
        let out_path = target_dir.join(rel);
        if let Some(p) = out_path.parent() {
            fs::create_dir_all(p)?;
        }
        let mut out = File::create(&out_path)?;
        io::copy(&mut entry, &mut out)?;
        report_progress("正在解压 3Dmigoto 核心文件...", (i + 1) as u64, total, 0);
    }
    Ok(())
}

fn build_profile_from_request(req: &DeployRequest, existing: &OverlayProfile) -> OverlayProfile {
    let mut prof = existing.clone();
    prof.enabled = req.enable_overlay;
    prof.hide_green_text = req.hide_green_text;
    prof.auto_load_on_start = req.auto_load_profile;
    if !req.toggle_hotkey.trim().is_empty() {
        prof.toggle_hotkey = req.toggle_hotkey.trim().to_string();
    }
    prof.glass_opacity = req.glass_opacity.clamp(0.20, 0.95);
    prof.glass_blur = req.glass_blur.clamp(0.0, 48.0);
    prof.stereo_enabled = req.stereo_enabled;
    prof.stereo_mode = req.stereo_mode.clone();
    prof.separation = req.separation;
    prof.convergence = req.convergence;
    if !req.hidden_rules.is_empty() {
        prof.hidden_rules = req.hidden_rules.clone();
    }
    prof
}

fn apply_d3dx_ini_updates(
    target_dir: &Path,
    req: &DeployRequest,
    proxy_chain_dll: Option<&str>,
) -> Result<()> {
    let ini_path = target_dir.join("d3dx.ini");
    let existing = fs::read_to_string(&ini_path).unwrap_or_default();

    let mut updates = vec![
        // hunting=2: keeps ALL hotkeys & hunting features alive while hiding green text on launch!
        IniEntry {
            section: "Hunting".into(),
            key: "hunting".into(),
            value: if req.hide_green_text { "2".into() } else { "1".into() },
        },
        IniEntry {
            section: "Logging".into(),
            key: "show_warnings".into(),
            value: if req.hide_green_text { "0".into() } else { "1".into() },
        },
        IniEntry {
            section: "Include".into(),
            key: "include_recursive".into(),
            value: "Mods".into(),
        },
    ];

    if let Some(proxy) = proxy_chain_dll {
        updates.push(IniEntry {
            section: "System".into(),
            key: "proxy_d3d11".into(),
            value: proxy.to_string(),
        });
    }

    if req.stereo_enabled {
        updates.push(IniEntry {
            section: "Stereo".into(),
            key: "automatic_mode".into(),
            value: "1".into(),
        });
        updates.push(IniEntry {
            section: "Stereo".into(),
            key: "separation".into(),
            value: format!("{:.1}", req.separation),
        });
        updates.push(IniEntry {
            section: "Stereo".into(),
            key: "convergence".into(),
            value: format!("{:.2}", req.convergence),
        });
    }

    for extra in &req.extra_ini_entries {
        if !extra.section.is_empty() && !extra.key.is_empty() {
            updates.push(extra.clone());
        }
    }

    let merged = merge_ini_lossless(&existing, &updates);
    fs::write(&ini_path, merged)?;
    Ok(())
}

fn deploy_overlay_dll(target_dir: &Path, native_dir: &Path, is_x86: bool) -> Result<bool> {
    let src_name = if is_x86 {
        "MigotoStudioOverlay_x86.dll"
    } else {
        "MigotoStudioOverlay_x64.dll"
    };
    let src = native_dir.join(src_name);
    if !src.exists() {
        return Ok(false);
    }
    let dst = target_dir.join("MigotoStudioOverlay.dll");
    fs::copy(&src, &dst).with_context(|| format!("复制游戏内覆层失败: {}", src.display()))?;
    Ok(true)
}

const PARKED_DX11: &str = ".migotostudio-d3d11.disabled";
const DXGI_MARKER: &str = ".migotostudio_dxgi";

fn is_managed_dx11(dir: &Path) -> bool {
    dir.join("MigotoStudioOverlay.dll").is_file() &&
        fs::read_to_string(dir.join("d3dx.ini")).unwrap_or_default().lines().any(|line|
            line.split_once('=').is_some_and(|(k,v)| k.trim().eq_ignore_ascii_case("proxy_d3d11")
                && v.trim().eq_ignore_ascii_case("MigotoStudioOverlay.dll")))
}

// Suspend just the managed DX11 entry point. Keep mods, profiles and INI files.
fn suspend_dx11(dir: &Path) -> Result<bool> {
    let dll = dir.join("d3d11.dll");
    if !dll.exists() || !is_managed_dx11(dir) { return Ok(false); }
    let parked = dir.join(PARKED_DX11);
    if parked.exists() { bail!("发现两份 DX11 核心，请检查目录，已保留原文件。"); }
    fs::rename(dll, parked).context("暂停 DX11 失败，请先退出游戏")?;
    Ok(true)
}

fn suspend_dx12(dir: &Path) -> Result<()> {
    let marker = dir.join(DXGI_MARKER);
    if !marker.exists() { return Ok(()); }
    if fs::read_to_string(&marker)?.trim() != "MigotoStudio DXGI Overlay" {
        bail!("DXGI 文件来源不明，已保留。");
    }
    let dll = dir.join("dxgi.dll");
    if dll.exists() { fs::remove_file(&dll).context("切换 DX12 失败，请先退出游戏")?; }
    fs::remove_file(marker)?;
    let backup = dir.join("dxgi_orig_proxy.dll");
    if backup.exists() { fs::rename(backup, dll)?; }
    Ok(())
}

pub fn deploy_game(req: &DeployRequest) -> Result<String> {
    reset_cancel();
    let info = detect_game(&req.game_dir)?;
    let target_dir = PathBuf::from(&info.target_dir);
    let cache_dir = PathBuf::from(req.cache_dir.trim());
    let native_dir = PathBuf::from(req.native_dir.trim());
    let is_x86 = info.arch.eq_ignore_ascii_case("x86");

    let chosen_backend = match req.backend_mode.to_ascii_lowercase().as_str() {
        "3dmigoto" => "3dmigoto".to_string(),
        "dx12_overlay" => "dx12_overlay".to_string(),
        "shadertoggler" => "shadertoggler".to_string(),
        _ => {
            if req.force_dx11_unreal && info.engine == "Unreal" {
                "3dmigoto".to_string()
            } else {
                info.recommended_backend.clone()
            }
        }
    };

    if chosen_backend == "dx12_overlay" {
        // Universal Native DX12 (and DX11) Frosted-Glass Overlay via dxgi.dll proxy
        let src_name = if is_x86 {
            "MigotoStudioOverlay_x86.dll"
        } else {
            "MigotoStudioOverlay_x64.dll"
        };
        let src = native_dir.join(src_name);
        if !src.exists() {
            bail!("未找到内置毛玻璃面板模块: {}", src.display());
        }

        let dxgi_dst = target_dir.join("dxgi.dll");
        let marker = target_dir.join(".migotostudio_dxgi");
        let dxgi_backup = target_dir.join("dxgi_orig_proxy.dll");
        let external = dxgi_dst.exists() && !marker.exists();
        if external && dxgi_backup.exists() { bail!("已有 DXGI 备份，无法安全覆盖第三方文件。"); }
        let parked = suspend_dx11(&target_dir)?;
        let staged = target_dir.join(".migotostudio-dxgi.tmp");
        let result = (|| -> Result<()> {
            fs::copy(&src, &staged)?;
            if external { fs::rename(&dxgi_dst, &dxgi_backup)?; }
            fs::write(&marker, "MigotoStudio DXGI Overlay\r\n")?;
            fs::rename(&staged, &dxgi_dst)?;
            Ok(())
        })();
        if let Err(err) = result {
            let _ = fs::remove_file(staged);
            if parked { fs::rename(target_dir.join(PARKED_DX11), target_dir.join("d3d11.dll"))?; }
            if !dxgi_dst.exists() {
                let _ = fs::remove_file(marker);
                if external { fs::rename(dxgi_backup, dxgi_dst)?; }
            }
            return Err(err.context("部署 DX12 失败，请退出游戏再试"));
        }

        let existing_prof = load_overlay_profile(&target_dir);
        let prof = build_profile_from_request(req, &existing_prof);
        save_overlay_profile(&target_dir, &prof)?;

        return Ok(format!(
            "已为 {} ({} · {}) 部署原生 DX12 毛玻璃控制台（dxgi.dll，目标目录：{}）。\n无需安装 ReShade，进游戏按 {} 即可呼出面板（支持 PSO/Shader 隐藏保存与虚幻画质去糊优化）。",
            info.engine,
            info.graphics_api,
            info.arch,
            target_dir.display(),
            prof.toggle_hotkey
        ));
    }

    if chosen_backend == "shadertoggler" {
        // Deploy ShaderToggler addon from official ZIP + pre-configured ShaderToggler.ini (DX12 / Vulkan / UE5)
        let (zip_url, zip_name) = if is_x86 {
            (SHADERTOGGLER_X86_ZIP_URL, "ShaderToggler_x86_101.zip")
        } else {
            (SHADERTOGGLER_X64_ZIP_URL, "ShaderToggler_v122.zip")
        };

        let cached_zip = download_to_cache(
            zip_url,
            &cache_dir,
            zip_name,
            &req.mirror_prefix,
            "正在下载 ShaderToggler 插件包",
        )?;
        let addon_name = extract_shadertoggler_zip(&cached_zip, &target_dir)?;

        let st_ini = target_dir.join("ShaderToggler.ini");
        if !st_ini.exists() {
            let default_st = "[General]\r\nAmountGroups=1\r\n[Group0_General]\r\nName=MigotoStudio_Hidden\r\nToggleKey=113\r\nActiveAtStartup=True\r\n";
            fs::write(&st_ini, default_st)?;
        }

        let existing_prof = load_overlay_profile(&target_dir);
        let prof = build_profile_from_request(req, &existing_prof);
        save_overlay_profile(&target_dir, &prof)?;

        let reshade_note = if info.has_reshade {
            format!("已检测到 ReShade，{} 已自动部署就位。", addon_name)
        } else {
            format!("已部署 {} 与启动自动生效配置；若该目录尚未安装 ReShade (Full Add-on 版)，请在工作台点「ReShade 官网」安装至该目录。", addon_name)
        };
        return Ok(format!(
            "已为 {} ({} · {}) 部署 ShaderToggler 方案（目标目录：{}）。\n{}",
            info.engine,
            info.graphics_api,
            info.arch,
            target_dir.display(),
            reshade_note
        ));
    }

    // Backend: 3Dmigoto + MigotoStudio Frosted-Glass Overlay (DX11)
    let mut proxy_chain_dll: Option<String> = None;
    let d3d11_path = target_dir.join("d3d11.dll");
    let backup_proxy = target_dir.join("d3d11_orig_proxy.dll");

    // Preserve third-party d3d11.dll (e.g. ReShade / SpecialK) via proxy_d3d11 chaining
    if info.has_d3d11_conflict && d3d11_path.exists() && !backup_proxy.exists() {
        fs::rename(&d3d11_path, &backup_proxy)?;
        proxy_chain_dll = Some("d3d11_orig_proxy.dll".to_string());
    } else if backup_proxy.exists() {
        proxy_chain_dll = Some("d3d11_orig_proxy.dll".to_string());
    }

    let parked = target_dir.join(PARKED_DX11);
    let resume = parked.is_file() && !d3d11_path.exists();
    if resume { fs::rename(&parked, &d3d11_path)?; }
    if req.force_reinstall || (!info.has_3dmigoto && !resume) {
        let zip_path = download_to_cache(
            THREEDMIGOTO_RELEASE_ZIP,
            &cache_dir,
            "3Dmigoto-1.3.16.zip",
            &req.mirror_prefix,
            "正在下载 3Dmigoto 官方核心包",
        )?;
        extract_3dmigoto_arch(&zip_path, &target_dir, is_x86)?;
    }

    fs::create_dir_all(target_dir.join("Mods"))?;
    fs::create_dir_all(target_dir.join("ShaderFixes"))?;

    let mut overlay_deployed = false;
    if req.enable_overlay {
        overlay_deployed = deploy_overlay_dll(&target_dir, &native_dir, is_x86)?;
        if overlay_deployed {
            // Chain MigotoStudioOverlay.dll if no other proxy_d3d11 is set
            if proxy_chain_dll.is_none() {
                proxy_chain_dll = Some("MigotoStudioOverlay.dll".to_string());
            }
        }
    }

    apply_d3dx_ini_updates(&target_dir, req, proxy_chain_dll.as_deref())?;

    let existing_prof = load_overlay_profile(&target_dir);
    let prof = build_profile_from_request(req, &existing_prof);
    save_overlay_profile(&target_dir, &prof)?;
    write_hidden_rules_ini(&target_dir, &prof)?;

    suspend_dx12(&target_dir)?;
    let overlay_msg = if overlay_deployed {
        "游戏内半透明毛玻璃控制台已部署（零绿字，按 Insert 呼出）"
    } else if req.enable_overlay {
        "3Dmigoto 已配置为无绿字静默模式（hunting=2, show_warnings=0）"
    } else {
        "未启用游戏内覆层（仅部署 3Dmigoto 核心）"
    };

    Ok(format!(
        "3Dmigoto 部署成功（{} · {} · 目标目录：{}）。\n{}",
        info.engine,
        info.arch,
        target_dir.display(),
        overlay_msg
    ))
}

pub fn save_config_only(req: &DeployRequest) -> Result<String> {
    let info = detect_game(&req.game_dir)?;
    let target_dir = PathBuf::from(&info.target_dir);

    let existing_prof = load_overlay_profile(&target_dir);
    let prof = build_profile_from_request(req, &existing_prof);
    save_overlay_profile(&target_dir, &prof)?;

    if target_dir.join("d3dx.ini").exists() {
        apply_d3dx_ini_updates(&target_dir, req, None)?;
        write_hidden_rules_ini(&target_dir, &prof)?;
        return Ok("已无损保存 d3dx.ini、隐藏规则与毛玻璃配置，进游戏按 F10 即可热重载生效！".into());
    }

    Ok("已保存 migotostudio_profile.json 配置。".into())
}

pub fn read_game_config(raw_dir: &str) -> Result<GameConfigDto> {
    let info = detect_game(raw_dir)?;
    let target_dir = PathBuf::from(&info.target_dir);
    let d3dx_ini = target_dir.join("d3dx.ini");
    let config_path = info
        .config_path
        .clone()
        .unwrap_or_else(|| d3dx_ini.to_string_lossy().to_string());

    let all_ini_entries = if d3dx_ini.exists() {
        let text = fs::read_to_string(&d3dx_ini).unwrap_or_default();
        parse_ini_entries(&text)
    } else {
        Vec::new()
    };

    let profile = load_overlay_profile(&target_dir);
    let mods = scan_mods(&target_dir);

    Ok(GameConfigDto {
        target_dir: info.target_dir,
        config_path,
        profile,
        mods,
        all_ini_entries,
    })
}

pub fn toggle_mod(raw_dir: &str, rel_path: &str, enable: bool) -> Result<String> {
    let info = detect_game(raw_dir)?;
    let mods_dir = PathBuf::from(&info.target_dir).join("Mods");
    let src = mods_dir.join(rel_path);
    if !src.exists() {
        bail!("找不到目标 Mod: {}", src.display());
    }
    let clean_name = if rel_path.to_ascii_uppercase().starts_with("DISABLED") {
        rel_path[8..].trim_start_matches(|c| c == '_' || c == ' ' || c == '-').to_string()
    } else {
        rel_path.to_string()
    };
    let new_name = if enable {
        clean_name
    } else {
        format!("DISABLED_{}", clean_name)
    };
    let dst = mods_dir.join(&new_name);
    if src != dst {
        fs::rename(&src, &dst)?;
    }
    Ok(new_name)
}

pub fn uninstall_game(req: &UninstallRequest) -> Result<String> {
    let info = detect_game(&req.game_dir)?;
    let target_dir = PathBuf::from(&info.target_dir);

    let files_to_remove = [
        PARKED_DX11,
        "d3dcompiler_46.dll",
        "nvapi64.dll",
        "nvapi.dll",
        "d3dx.ini",
        "d3d11_log.txt",
        "MigotoStudioOverlay.dll",
        "ShaderToggler.addon64",
        "ShaderToggler.addon32",
    ];
    if info.has_3dmigoto { fs::remove_file(target_dir.join("d3d11.dll"))?; }
    for f in files_to_remove {
        let p = target_dir.join(f);
        if p.exists() {
            let _ = fs::remove_file(p);
        }
    }

    // Remove DX12 dxgi.dll overlay only if it was deployed by MigotoStudio
    suspend_dx12(&target_dir)?;

    // Restore original third-party d3d11.dll if we chained it
    let backup_proxy = target_dir.join("d3d11_orig_proxy.dll");
    if backup_proxy.exists() {
        let _ = fs::rename(&backup_proxy, target_dir.join("d3d11.dll"));
    }

    if !req.keep_mods_and_rules {
        let _ = fs::remove_file(target_dir.join("migotostudio_profile.json"));
        let _ = fs::remove_file(target_dir.join("ShaderToggler.ini"));
        let _ = fs::remove_dir_all(target_dir.join("Mods"));
        let _ = fs::remove_dir_all(target_dir.join("ShaderFixes"));
    }

    Ok(if req.keep_mods_and_rules {
        "已卸载核心注入文件并还原环境（已为你保留 Mods 目录与隐藏规则）。".into()
    } else {
        "已彻底卸载并清理全部相关文件。".into()
    })
}

pub fn list_cache(cache_dir_str: &str) -> Result<CacheInfo> {
    let pkg_dir = PathBuf::from(cache_dir_str).join("packages");
    let mut files = Vec::new();
    let mut total_bytes = 0u64;

    if pkg_dir.is_dir() {
        if let Ok(entries) = fs::read_dir(&pkg_dir) {
            for e in entries.flatten() {
                let p = e.path();
                if p.is_file() {
                    let size = e.metadata().map(|m| m.len()).unwrap_or(0);
                    total_bytes += size;
                    files.push(CacheFileEntry {
                        name: e.file_name().to_string_lossy().to_string(),
                        size_bytes: size,
                    });
                }
            }
        }
    }
    files.sort_by(|a, b| a.name.cmp(&b.name));

    Ok(CacheInfo {
        cache_dir: pkg_dir.to_string_lossy().to_string(),
        file_count: files.len(),
        total_bytes,
        files,
    })
}

pub fn clear_cache(cache_dir_str: &str) -> Result<String> {
    let pkg_dir = PathBuf::from(cache_dir_str).join("packages");
    if pkg_dir.is_dir() {
        fs::remove_dir_all(&pkg_dir)?;
    }
    fs::create_dir_all(&pkg_dir)?;
    Ok("本地缓存池已清空。".into())
}

#[cfg(test)]
mod switching_tests {
    use super::*;
    #[test]
    fn preserves_foreign_dll_and_parks_managed_dx11_only() {
        let dir = std::env::temp_dir().join(format!("migoto-switch-{}",std::process::id()));
        fs::create_dir(&dir).unwrap();
        fs::write(dir.join("d3d11.dll"), "original").unwrap();
        assert!(!suspend_dx11(&dir).unwrap());
        fs::write(dir.join("d3dx.ini"), "proxy_d3d11 = MigotoStudioOverlay.dll").unwrap();
        fs::write(dir.join("MigotoStudioOverlay.dll"), "overlay").unwrap();
        assert!(suspend_dx11(&dir).unwrap());
        assert_eq!(fs::read_to_string(dir.join(PARKED_DX11)).unwrap(),"original");
        fs::write(dir.join("dxgi.dll"), "foreign").unwrap();
        suspend_dx12(&dir).unwrap();
        assert_eq!(fs::read_to_string(dir.join("dxgi.dll")).unwrap(),"foreign");
        fs::remove_dir_all(&dir).unwrap();
    }
}
