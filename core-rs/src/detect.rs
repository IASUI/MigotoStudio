use std::fs::{self, File};
use std::io::{Read, Seek, SeekFrom};
use std::path::{Path, PathBuf};

use anyhow::{bail, Result};

use crate::ini::{load_overlay_profile, scan_mods};
use crate::models::GameInfo;

/// Detect PE architecture (x64 / x86) directly from the PE COFF header.
pub fn detect_pe_arch(exe_path: &Path) -> String {
    let Ok(mut f) = File::open(exe_path) else {
        return "Unknown".into();
    };
    let mut mz = [0u8; 64];
    if f.read_exact(&mut mz).is_err() || &mz[0..2] != b"MZ" {
        return "Unknown".into();
    }
    let pe_offset = u32::from_le_bytes([mz[60], mz[61], mz[62], mz[63]]) as u64;
    if f.seek(SeekFrom::Start(pe_offset)).is_err() {
        return "Unknown".into();
    }
    let mut pe = [0u8; 6];
    if f.read_exact(&mut pe).is_err() || &pe[0..4] != b"PE\0\0" {
        return "Unknown".into();
    }
    let machine = u16::from_le_bytes([pe[4], pe[5]]);
    match machine {
        0x8664 => "x64".into(),
        0x014c => "x86".into(),
        _ => "Unknown".into(),
    }
}

/// Inspect binary ASCII strings (up to first 16 MB) to infer DX11 / DX12 / Vulkan / OpenGL support.
fn detect_graphics_api(exe_path: &Path, target_dir: &Path, engine: &str) -> String {
    let mut has_dx11 = false;
    let mut has_dx12 = false;
    let mut has_vulkan = false;
    let mut has_opengl = false;

    if let Ok(mut f) = File::open(exe_path) {
        let mut buf = vec![0u8; 16 * 1024 * 1024];
        if let Ok(n) = f.read(&mut buf) {
            let slice = &buf[..n];
            let lower: Vec<u8> = slice.iter().map(|b| b.to_ascii_lowercase()).collect();
            let contains = |needle: &[u8]| lower.windows(needle.len()).any(|w| w == needle);
            has_dx11 = contains(b"d3d11.dll") || contains(b"d3d11createdevice");
            has_dx12 = contains(b"d3d12.dll") || contains(b"d3d12createdevice");
            has_vulkan = contains(b"vulkan-1.dll");
            has_opengl = contains(b"opengl32.dll");
        }
    }

    // Unity games often load DX11/DX12 via UnityPlayer.dll
    let unity_player = target_dir.join("UnityPlayer.dll");
    if unity_player.exists() && !has_dx11 && !has_dx12 {
        has_dx11 = true;
    }

    // Unreal Engine 5 defaults to DX12 when D3D12Core.dll or D3D12 folder is present
    if engine == "Unreal" && (target_dir.join("D3D12").exists() || target_dir.join("D3D12Core.dll").exists()) {
        has_dx12 = true;
    }

    match (has_dx11, has_dx12, has_vulkan, has_opengl) {
        (true, true, _, _) => "DX11/DX12".into(),
        (false, true, _, _) => "DX12".into(),
        (true, false, _, _) => "DX11".into(),
        (false, false, true, _) => "Vulkan".into(),
        (false, false, false, true) => "OpenGL".into(),
        _ => "Unknown".into(),
    }
}

/// Automatically penetrate Unreal Engine root folders to locate `<Game>\Binaries\Win64\*-Win64-Shipping.exe`.
fn resolve_unreal_shipping_exe(root: &Path) -> Option<PathBuf> {
    let entries = fs::read_dir(root).ok()?;
    for entry in entries.flatten() {
        let p = entry.path();
        if !p.is_dir() {
            continue;
        }
        let win64 = p.join("Binaries").join("Win64");
        if win64.is_dir() {
            if let Some(exe) = find_shipping_exe_in(&win64) {
                return Some(exe);
            }
        }
        let win32 = p.join("Binaries").join("Win32");
        if win32.is_dir() {
            if let Some(exe) = find_shipping_exe_in(&win32) {
                return Some(exe);
            }
        }
    }
    // Also check if user already pointed directly at `<Project>\Binaries\Win64`
    if root.file_name().map(|n| n.to_string_lossy().eq_ignore_ascii_case("Win64") || n.to_string_lossy().eq_ignore_ascii_case("Win32")).unwrap_or(false) {
        return find_shipping_exe_in(root);
    }
    None
}

fn find_shipping_exe_in(dir: &Path) -> Option<PathBuf> {
    let mut best: Option<(u64, PathBuf)> = None;
    for entry in fs::read_dir(dir).ok()?.flatten() {
        let p = entry.path();
        if !p.is_file() { continue; }
        let name = p.file_name()?.to_string_lossy().to_ascii_lowercase();
        if !name.ends_with(".exe") { continue; }
        if name.contains("crashreport") || name.contains("unins") || name.contains("prereq") {
            continue;
        }
        let size = entry.metadata().map(|m| m.len()).unwrap_or(0);
        let bonus = if name.contains("shipping") { 100_000_000u64 } else { 0 };
        let score = size + bonus;
        if best.as_ref().map(|(s, _)| score > *s).unwrap_or(true) {
            best = Some((score, p));
        }
    }
    best.map(|(_, p)| p)
}

fn find_main_exe_in_dir(dir: &Path) -> Option<PathBuf> {
    let mut best: Option<(u64, PathBuf)> = None;
    for entry in fs::read_dir(dir).ok()?.flatten() {
        let p = entry.path();
        if !p.is_file() { continue; }
        let name = p.file_name()?.to_string_lossy().to_ascii_lowercase();
        if !name.ends_with(".exe") { continue; }
        if name.contains("crashhandler") || name.contains("unins") || name.contains("setup") || name.contains("redist") {
            continue;
        }
        let size = entry.metadata().map(|m| m.len()).unwrap_or(0);
        if best.as_ref().map(|(s, _)| size > *s).unwrap_or(true) {
            best = Some((size, p));
        }
    }
    best.map(|(_, p)| p)
}

fn is_unity_dir(dir: &Path) -> bool {
    if dir.join("UnityPlayer.dll").exists() {
        return true;
    }
    if let Ok(entries) = fs::read_dir(dir) {
        for e in entries.flatten() {
            if e.path().is_dir() && e.file_name().to_string_lossy().ends_with("_Data") {
                return true;
            }
        }
    }
    false
}

pub fn detect_game(raw_input: &str) -> Result<GameInfo> {
    let trimmed = raw_input.trim().trim_matches('"');
    if trimmed.is_empty() {
        bail!("请先选择或拖入游戏目录 / 主程序 .exe");
    }
    let input_path = PathBuf::from(trimmed);
    if !input_path.exists() {
        bail!("路径不存在: {}", trimmed);
    }

    let (base_dir, explicit_exe) = if input_path.is_file() {
        let parent = input_path.parent().map(|p| p.to_path_buf()).unwrap_or_else(|| input_path.clone());
        (parent, Some(input_path.clone()))
    } else {
        (input_path.clone(), None)
    };

    // Detect engine & resolve actual target_dir + exe
    let (engine, target_exe) = if let Some(ue_exe) = resolve_unreal_shipping_exe(&base_dir) {
        ("Unreal".to_string(), Some(ue_exe))
    } else if base_dir.join("Engine").is_dir() && explicit_exe.is_some() {
        ("Unreal".to_string(), explicit_exe)
    } else if is_unity_dir(&base_dir) {
        ("Unity".to_string(), explicit_exe.or_else(|| find_main_exe_in_dir(&base_dir)))
    } else {
        ("Generic".to_string(), explicit_exe.or_else(|| find_main_exe_in_dir(&base_dir)))
    };

    let target_dir = target_exe
        .as_ref()
        .and_then(|e| e.parent().map(|p| p.to_path_buf()))
        .unwrap_or_else(|| base_dir.clone());

    let exe_name = target_exe
        .as_ref()
        .and_then(|e| e.file_name().map(|n| n.to_string_lossy().to_string()));

    let arch = target_exe
        .as_ref()
        .map(|e| detect_pe_arch(e))
        .unwrap_or_else(|| "Unknown".into());

    let graphics_api = target_exe
        .as_ref()
        .map(|e| detect_graphics_api(e, &target_dir, &engine))
        .unwrap_or_else(|| "Unknown".into());

    let d3dx_ini = target_dir.join("d3dx.ini");
    let d3d11_dll = target_dir.join("d3d11.dll");
    let has_3dmigoto = d3dx_ini.exists() && d3d11_dll.exists();
    let has_dxgi_overlay = target_dir.join(".migotostudio_dxgi").exists() && target_dir.join("dxgi.dll").exists();
    let has_overlay = has_dxgi_overlay
        || target_dir.join("MigotoStudioOverlay.dll").exists()
        || target_dir.join("MigotoStudioOverlay_x64.dll").exists()
        || target_dir.join("MigotoStudioOverlay_x86.dll").exists();
    let has_reshade = target_dir.join("ReShade.ini").exists() || (target_dir.join("dxgi.dll").exists() && !has_dxgi_overlay);
    let has_shader_toggler = target_dir.join("ShaderToggler.addon64").exists()
        || target_dir.join("ShaderToggler.addon32").exists()
        || target_dir.join("ShaderToggler.addon").exists();

    let has_d3d11_conflict = d3d11_dll.exists() && !d3dx_ini.exists();
    let conflict_note = if has_d3d11_conflict {
        Some("检测到目录已有第三方 d3d11.dll（如 ReShade / SpecialK），部署时将自动备份并配置 proxy_d3d11 链式共存".into())
    } else {
        None
    };

    // Smart multi-backend recommendation
    let (recommended_backend, recommendation_reason) = if graphics_api == "Vulkan" {
        (
            "shadertoggler".to_string(),
            "检测到 Vulkan 图形接口，推荐使用 ReShade Full Add-on + ShaderToggler".to_string(),
        )
    } else if graphics_api == "DX12" || (engine == "Unreal" && graphics_api == "DX11/DX12") {
        (
            "dx12_overlay".to_string(),
            "检测到 DX12 / 虚幻引擎：自动推荐原生 DX12 毛玻璃面板（dxgi.dll 零依赖，进游戏按 Insert 即可隐藏物体并去糊；也可勾选 -dx11 走 3Dmigoto）".to_string(),
        )
    } else {
        (
            "3dmigoto".to_string(),
            "DX11 架构最佳匹配：3Dmigoto + MigotoStudio 无绿字毛玻璃控制台（支持 PS/VS/IB 全维度隐藏与自动载入）".to_string(),
        )
    };

    let config_path = if d3dx_ini.exists() {
        Some(d3dx_ini.to_string_lossy().to_string())
    } else if target_dir.join("ShaderToggler.ini").exists() {
        Some(target_dir.join("ShaderToggler.ini").to_string_lossy().to_string())
    } else {
        None
    };

    let mods_dir_path = target_dir.join("Mods");
    let mods_dir = if mods_dir_path.is_dir() {
        Some(mods_dir_path.to_string_lossy().to_string())
    } else {
        None
    };

    let profile = load_overlay_profile(&target_dir);
    let mods = scan_mods(&target_dir);

    Ok(GameInfo {
        input_dir: base_dir.to_string_lossy().to_string(),
        target_dir: target_dir.to_string_lossy().to_string(),
        exe_name,
        engine,
        arch,
        graphics_api,
        has_3dmigoto,
        has_overlay,
        has_reshade,
        has_shader_toggler,
        has_d3d11_conflict,
        conflict_note,
        recommended_backend,
        recommendation_reason,
        config_path,
        mods_dir,
        hidden_rule_count: profile.hidden_rules.len(),
        mod_count: mods.len(),
    })
}
