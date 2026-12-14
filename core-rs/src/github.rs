use std::ffi::{c_char, CString};
use std::fs::{self, File};
use std::io::{Read, Write};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Mutex, OnceLock};
use std::time::{Duration, Instant};

use anyhow::{anyhow, bail, Context, Result};
use reqwest::blocking::Client;

use crate::models::AppUpdateInfo;

pub type ProgressCallback = extern "C" fn(stage: *const c_char, downloaded: u64, total: u64, speed_bps: u64);

static PROGRESS_CB: OnceLock<Mutex<Option<ProgressCallback>>> = OnceLock::new();
static CANCEL_FLAG: AtomicBool = AtomicBool::new(false);

pub fn set_progress_callback(cb: Option<ProgressCallback>) {
    let lock = PROGRESS_CB.get_or_init(|| Mutex::new(None));
    if let Ok(mut guard) = lock.lock() {
        *guard = cb;
    }
}

pub fn reset_cancel() {
    CANCEL_FLAG.store(false, Ordering::SeqCst);
}

pub fn request_cancel() {
    CANCEL_FLAG.store(true, Ordering::SeqCst);
}

pub fn is_cancelled() -> bool {
    CANCEL_FLAG.load(Ordering::SeqCst)
}

pub fn report_progress(stage: &str, downloaded: u64, total: u64, speed_bps: u64) {
    let lock = PROGRESS_CB.get_or_init(|| Mutex::new(None));
    if let Ok(guard) = lock.lock() {
        if let Some(cb) = *guard {
            if let Ok(cs) = CString::new(stage) {
                cb(cs.as_ptr(), downloaded, total, speed_bps);
            }
        }
    }
}

pub fn build_http_client() -> Result<Client> {
    let mut builder = Client::builder()
        .user_agent("MigotoStudio/1.0 (+https://github.com/IASUI/MigotoStudio)")
        .connect_timeout(Duration::from_secs(20))
        .timeout(Duration::from_secs(300));

    // Respect Windows system proxy automatically if set in env or registry
    if let Some(proxy_url) = detect_windows_proxy() {
        if let Ok(p) = reqwest::Proxy::all(&proxy_url) {
            builder = builder.proxy(p);
        }
    }
    builder.build().context("创建 HTTP 客户端失败")
}

#[cfg(windows)]
fn detect_windows_proxy() -> Option<String> {
    for k in ["HTTPS_PROXY", "https_proxy", "HTTP_PROXY", "http_proxy", "ALL_PROXY"] {
        if let Ok(v) = std::env::var(k) {
            let t = v.trim();
            if !t.is_empty() {
                return Some(t.to_string());
            }
        }
    }
    None
}

#[cfg(not(windows))]
fn detect_windows_proxy() -> Option<String> {
    None
}

pub fn apply_mirror(url: &str, mirror_prefix: &str) -> String {
    let m = mirror_prefix.trim();
    if m.is_empty() || !url.starts_with("https://github.com/") {
        return url.to_string();
    }
    let prefix = if m.ends_with('/') { m.to_string() } else { format!("{}/", m) };
    format!("{}{}", prefix, url)
}

pub fn download_to_cache(
    url: &str,
    cache_dir: &Path,
    filename: &str,
    mirror_prefix: &str,
    stage_label: &str,
) -> Result<PathBuf> {
    let pkg_dir = cache_dir.join("packages");
    fs::create_dir_all(&pkg_dir)?;
    let target = pkg_dir.join(filename);
    if target.exists() && target.metadata().map(|m| m.len() > 1024).unwrap_or(false) {
        report_progress(&format!("命中本地缓存: {}", filename), 1, 1, 0);
        return Ok(target);
    }

    let final_url = apply_mirror(url, mirror_prefix);
    let client = build_http_client()?;
    let tmp = pkg_dir.join(format!("{}.part", filename));

    let mut last_err = None;
    for attempt in 1..=3 {
        if is_cancelled() {
            bail!("用户已取消下载");
        }
        report_progress(&format!("{} (尝试 {}/3)...", stage_label, attempt), 0, 0, 0);
        match client.get(&final_url).send() {
            Ok(mut resp) if resp.status().is_success() => {
                let total = resp.content_length().unwrap_or(0);
                let mut out = File::create(&tmp)?;
                let mut buf = [0u8; 64 * 1024];
                let mut downloaded = 0u64;
                let start = Instant::now();
                let mut last_tick = Instant::now();

                loop {
                    if is_cancelled() {
                        drop(out);
                        let _ = fs::remove_file(&tmp);
                        bail!("用户已取消下载");
                    }
                    let n = resp.read(&mut buf)?;
                    if n == 0 {
                        break;
                    }
                    out.write_all(&buf[..n])?;
                    downloaded += n as u64;
                    if last_tick.elapsed() >= Duration::from_millis(120) {
                        let secs = start.elapsed().as_secs_f64().max(0.05);
                        let speed = (downloaded as f64 / secs) as u64;
                        report_progress(stage_label, downloaded, total, speed);
                        last_tick = Instant::now();
                    }
                }
                out.flush()?;
                drop(out);
                let _ = fs::remove_file(&target);
                fs::rename(&tmp, &target)?;
                report_progress(&format!("下载完成: {}", filename), downloaded, total.max(downloaded), 0);
                return Ok(target);
            }
            Ok(resp) => {
                last_err = Some(anyhow!("HTTP {} ({})", resp.status(), final_url));
            }
            Err(e) => {
                last_err = Some(anyhow!("网络请求失败: {}", e));
            }
        }
        std::thread::sleep(Duration::from_millis(800));
    }

    Err(last_err.unwrap_or_else(|| anyhow!("下载失败: {}", final_url)))
}

/// Compare SemVer strings such as `1.0.0-beta.1` < `1.0.0` < `1.0.1`.
pub fn is_version_newer(latest: &str, current: &str) -> bool {
    let parse = |s: &str| {
        let s = s.split('+').next().unwrap_or(s);
        let clean = s.trim().trim_start_matches('v').trim_start_matches('V');
        let (core, pre) = match clean.split_once('-') {
            Some((c, p)) => (c, Some(p)),
            None => (clean, None),
        };
        let mut nums = core.split('.').map(|x| x.parse::<u32>().unwrap_or(0));
        let triple = (
            nums.next().unwrap_or(0),
            nums.next().unwrap_or(0),
            nums.next().unwrap_or(0),
        );
        let label = pre.unwrap_or("").to_ascii_lowercase();
        let kind = label.trim_end_matches(|c: char| c.is_ascii_digit()).trim_end_matches('.');
        let seq = label[kind.len()..].trim_start_matches('.').parse::<u32>().unwrap_or(0);
        let stage = match kind {
            "" if pre.is_none() => 4,
            "rc" => 3,
            "beta" => 2,
            "alpha" => 1,
            _ => 0,
        };
        (triple, stage, seq)
    };
    parse(latest) > parse(current)
}

/// Scrape `/releases` HTML for `/releases/tag/v...` links when GitHub REST API is rate-limited.
fn scrape_latest_beta_tag_from_html(client: &Client, owner: &str, repo: &str) -> Option<String> {
    let url = format!("https://github.com/{}/{}/releases", owner, repo);
    let html = client.get(&url).send().ok()?.text().ok()?;
    let needle = format!("/{}/{}/releases/tag/", owner, repo);
    let mut best: Option<String> = None;
    let mut rest = html.as_str();
    while let Some(pos) = rest.find(&needle) {
        rest = &rest[pos + needle.len()..];
        let end = rest
            .find(|c: char| c == '"' || c == '\'' || c == '?' || c == '#' || c == '<' || c.is_whitespace())
            .unwrap_or(rest.len());
        let tag = rest[..end].trim();
        if tag.starts_with('v') || tag.starts_with('V') {
            if best.as_ref().map(|b| is_version_newer(tag, b)).unwrap_or(true) {
                best = Some(tag.to_string());
            }
        }
    }
    best
}

/// Strictly separated Stable vs Beta update channel check with rate-limit-free HTML fallbacks.
pub fn check_app_update(
    owner: &str,
    repo: &str,
    current_version: &str,
    channel: &str,
    is_standalone: bool,
) -> Result<AppUpdateInfo> {
    let client = build_http_client()?;
    let include_beta = channel.eq_ignore_ascii_case("beta");
    let preferred_kw = if is_standalone { "Standalone" } else { "Portable" };

    // 1. Try GitHub Releases API first (rich release notes + exact prerelease flag)
    let api_url = format!("https://api.github.com/repos/{}/{}/releases?per_page=15", owner, repo);
    if let Ok(resp) = client.get(&api_url).send() {
        if resp.status().is_success() {
            if let Ok(list) = resp.json::<Vec<serde_json::Value>>() {
                let mut best_rel: Option<serde_json::Value> = None;
                let mut best_tag = String::new();

                for rel in list {
                    let draft = rel["draft"].as_bool().unwrap_or(false);
                    let pre = rel["prerelease"].as_bool().unwrap_or(false);
                    if draft {
                        continue;
                    }
                    let tag = rel["tag_name"].as_str().unwrap_or("").trim();
                    if tag.is_empty() {
                        continue;
                    }
                    // Strict channel filter: Stable channel NEVER considers prereleases or hyphenated tags
                    if !include_beta && (pre || tag.contains('-')) {
                        continue;
                    }
                    if best_rel.is_none() || is_version_newer(tag, &best_tag) {
                        best_tag = tag.to_string();
                        best_rel = Some(rel);
                    }
                }

                if let Some(rel) = best_rel {
                    let html_url = rel["html_url"].as_str().unwrap_or("").to_string();
                    let body = rel["body"].as_str().unwrap_or("").to_string();
                    let is_pre = rel["prerelease"].as_bool().unwrap_or(false);
                    let mut dl_url = None;
                    let mut asset_name = None;
                    if let Some(assets) = rel["assets"].as_array() {
                        for a in assets {
                            let name = a["name"].as_str().unwrap_or("");
                            if name.ends_with(".zip") && name.contains(preferred_kw) {
                                dl_url = a["browser_download_url"].as_str().map(|s| s.to_string());
                                asset_name = Some(name.to_string());
                                break;
                            }
                        }
                    }
                    return Ok(AppUpdateInfo {
                        current_version: current_version.to_string(),
                        latest_version: best_tag.clone(),
                        has_update: is_version_newer(&best_tag, current_version),
                        release_url: html_url,
                        download_url: dl_url,
                        asset_name,
                        release_notes: body,
                        is_prerelease: is_pre,
                    });
                }

                // API succeeded, but no matching release exists in this channel (e.g. Stable channel while only Beta exists)
                return Ok(AppUpdateInfo {
                    current_version: current_version.to_string(),
                    latest_version: current_version.to_string(),
                    has_update: false,
                    release_url: format!("https://github.com/{}/{}/releases", owner, repo),
                    download_url: None,
                    asset_name: None,
                    release_notes: if include_beta {
                        "当前测试版通道暂无可用版本。".into()
                    } else {
                        "当前正式版 (Stable) 通道暂无正式版发布；如需体验最新测试版，请切换至测试版 (Beta) 通道。".into()
                    },
                    is_prerelease: false,
                });
            }
        }
    }

    // 2. Rate-limit-free fallback strictly honoring the selected channel
    let zip_name = format!("{}-{}-win-x64.zip", repo, preferred_kw);
    if include_beta {
        if let Some(tag) = scrape_latest_beta_tag_from_html(&client, owner, repo) {
            let dl_url = format!(
                "https://github.com/{}/{}/releases/download/{}/{}",
                owner, repo, tag, zip_name
            );
            return Ok(AppUpdateInfo {
                current_version: current_version.to_string(),
                latest_version: tag.clone(),
                has_update: is_version_newer(&tag, current_version),
                release_url: format!("https://github.com/{}/{}/releases/tag/{}", owner, repo, tag),
                download_url: Some(dl_url),
                asset_name: Some(zip_name),
                release_notes: String::new(),
                is_prerelease: tag.contains("-beta") || tag.contains("-rc"),
            });
        }
        return Ok(AppUpdateInfo {
            current_version: current_version.to_string(),
            latest_version: current_version.to_string(),
            has_update: false,
            release_url: format!("https://github.com/{}/{}/releases", owner, repo),
            download_url: None,
            asset_name: None,
            release_notes: "当前测试版通道暂无可用更新。".into(),
            is_prerelease: true,
        });
    }

    // Stable fallback: /releases/latest ONLY valid when redirected to /releases/tag/<tag>
    let latest_url = format!("https://github.com/{}/{}/releases/latest", owner, repo);
    let resp = client.get(&latest_url).send().context("无法连接 GitHub 检查更新")?;
    let final_url = resp.url().to_string();
    if let Some((_, tag_part)) = final_url.split_once("/releases/tag/") {
        let tag = tag_part.split(['?', '#']).next().unwrap_or("").trim().to_string();
        if !tag.is_empty() && !tag.contains('-') {
            let dl_url = format!(
                "https://github.com/{}/{}/releases/download/{}/{}",
                owner, repo, tag, zip_name
            );
            return Ok(AppUpdateInfo {
                current_version: current_version.to_string(),
                latest_version: tag.clone(),
                has_update: is_version_newer(&tag, current_version),
                release_url: final_url,
                download_url: Some(dl_url),
                asset_name: Some(zip_name),
                release_notes: String::new(),
                is_prerelease: false,
            });
        }
    }

    Ok(AppUpdateInfo {
        current_version: current_version.to_string(),
        latest_version: current_version.to_string(),
        has_update: false,
        release_url: format!("https://github.com/{}/{}/releases", owner, repo),
        download_url: None,
        asset_name: None,
        release_notes: "当前正式版 (Stable) 通道暂无正式版发布；如需体验测试版，请切换至测试版 (Beta) 通道。".into(),
        is_prerelease: false,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_semver_comparison() {
        assert!(is_version_newer("v1.0.0-beta.10", "1.0.0-beta.9"));
        assert!(is_version_newer("v1.0.0-beta11", "1.0.0-beta.10+build.27"));
        assert!(!is_version_newer("v1.0.0-beta.10", "1.0.0-beta10"));
        assert!(is_version_newer("v1.0.0-rc.1", "1.0.0-beta.11"));
        assert!(is_version_newer("v1.0.0", "1.0.0-beta.1"));
        assert!(is_version_newer("v1.0.0-beta.2", "1.0.0-beta.1"));
        assert!(is_version_newer("v1.1.0", "1.0.9"));
        assert!(!is_version_newer("v1.0.0-beta.1", "1.0.0"));
        assert!(!is_version_newer("v1.0.0", "1.0.0"));
    }
}
