mod detect;
mod github;
mod ini;
mod installer;
mod models;

use std::ffi::{c_char, CStr, CString};
use std::path::PathBuf;

use models::{ApiResponse, DeployRequest, UninstallRequest};

fn to_c_json<T: serde::Serialize>(resp: ApiResponse<T>) -> *mut c_char {
    let json = serde_json::to_string(&resp)
        .unwrap_or_else(|_| r#"{"ok":false,"data":null,"error":"JSON 序列化失败"}"#.to_string());
    CString::new(json)
        .unwrap_or_else(|_| CString::new(r#"{"ok":false,"data":null,"error":"CString 转换失败"}"#).unwrap())
        .into_raw()
}

unsafe fn from_c_str(ptr: *const c_char) -> String {
    if ptr.is_null() {
        return String::new();
    }
    CStr::from_ptr(ptr).to_string_lossy().into_owned()
}

#[no_mangle]
pub unsafe extern "C" fn migoto_free_string(ptr: *mut c_char) {
    if !ptr.is_null() {
        let _ = CString::from_raw(ptr);
    }
}

#[no_mangle]
pub extern "C" fn migoto_set_progress_callback(cb: Option<github::ProgressCallback>) {
    github::set_progress_callback(cb);
}

#[no_mangle]
pub extern "C" fn migoto_cancel_operation() {
    github::request_cancel();
}

#[no_mangle]
pub unsafe extern "C" fn migoto_detect_game(game_dir: *const c_char) -> *mut c_char {
    let dir = from_c_str(game_dir);
    match detect::detect_game(&dir) {
        Ok(info) => to_c_json(ApiResponse::success(info)),
        Err(e) => to_c_json(ApiResponse::<()>::fail(e.to_string())),
    }
}

#[no_mangle]
pub unsafe extern "C" fn migoto_deploy(req_json: *const c_char) -> *mut c_char {
    let raw = from_c_str(req_json);
    match serde_json::from_str::<DeployRequest>(&raw) {
        Ok(req) => match installer::deploy_game(&req) {
            Ok(msg) => to_c_json(ApiResponse::success(msg)),
            Err(e) => to_c_json(ApiResponse::<()>::fail(e.to_string())),
        },
        Err(e) => to_c_json(ApiResponse::<()>::fail(format!("配置 JSON 解析失败: {}", e))),
    }
}

#[no_mangle]
pub unsafe extern "C" fn migoto_save_config(req_json: *const c_char) -> *mut c_char {
    let raw = from_c_str(req_json);
    match serde_json::from_str::<DeployRequest>(&raw) {
        Ok(req) => match installer::save_config_only(&req) {
            Ok(msg) => to_c_json(ApiResponse::success(msg)),
            Err(e) => to_c_json(ApiResponse::<()>::fail(e.to_string())),
        },
        Err(e) => to_c_json(ApiResponse::<()>::fail(format!("配置 JSON 解析失败: {}", e))),
    }
}

#[no_mangle]
pub unsafe extern "C" fn migoto_read_game_config(game_dir: *const c_char) -> *mut c_char {
    let dir = from_c_str(game_dir);
    match installer::read_game_config(&dir) {
        Ok(dto) => to_c_json(ApiResponse::success(dto)),
        Err(e) => to_c_json(ApiResponse::<()>::fail(e.to_string())),
    }
}

#[no_mangle]
pub unsafe extern "C" fn migoto_toggle_mod(
    game_dir: *const c_char,
    rel_path: *const c_char,
    enable: bool,
) -> *mut c_char {
    let dir = from_c_str(game_dir);
    let rel = from_c_str(rel_path);
    match installer::toggle_mod(&dir, &rel, enable) {
        Ok(new_name) => to_c_json(ApiResponse::success(new_name)),
        Err(e) => to_c_json(ApiResponse::<()>::fail(e.to_string())),
    }
}

#[no_mangle]
pub unsafe extern "C" fn migoto_uninstall(req_json: *const c_char) -> *mut c_char {
    let raw = from_c_str(req_json);
    match serde_json::from_str::<UninstallRequest>(&raw) {
        Ok(req) => match installer::uninstall_game(&req) {
            Ok(msg) => to_c_json(ApiResponse::success(msg)),
            Err(e) => to_c_json(ApiResponse::<()>::fail(e.to_string())),
        },
        Err(e) => to_c_json(ApiResponse::<()>::fail(format!("卸载 JSON 解析失败: {}", e))),
    }
}

#[no_mangle]
pub unsafe extern "C" fn migoto_list_cache(cache_dir: *const c_char) -> *mut c_char {
    let dir = from_c_str(cache_dir);
    match installer::list_cache(&dir) {
        Ok(info) => to_c_json(ApiResponse::success(info)),
        Err(e) => to_c_json(ApiResponse::<()>::fail(e.to_string())),
    }
}

#[no_mangle]
pub unsafe extern "C" fn migoto_clear_cache(cache_dir: *const c_char) -> *mut c_char {
    let dir = from_c_str(cache_dir);
    match installer::clear_cache(&dir) {
        Ok(msg) => to_c_json(ApiResponse::success(msg)),
        Err(e) => to_c_json(ApiResponse::<()>::fail(e.to_string())),
    }
}

#[no_mangle]
pub unsafe extern "C" fn migoto_check_app_update(
    owner: *const c_char,
    repo: *const c_char,
    current_version: *const c_char,
    channel: *const c_char,
    is_standalone: bool,
) -> *mut c_char {
    let o = from_c_str(owner);
    let r = from_c_str(repo);
    let v = from_c_str(current_version);
    let ch = from_c_str(channel);
    match github::check_app_update(&o, &r, &v, &ch, is_standalone) {
        Ok(info) => to_c_json(ApiResponse::success(info)),
        Err(e) => to_c_json(ApiResponse::<()>::fail(e.to_string())),
    }
}

#[no_mangle]
pub unsafe extern "C" fn migoto_download_app_update(
    url: *const c_char,
    dest_dir: *const c_char,
    filename: *const c_char,
    mirror_prefix: *const c_char,
) -> *mut c_char {
    let u = from_c_str(url);
    let d = PathBuf::from(from_c_str(dest_dir));
    let f = from_c_str(filename);
    let m = from_c_str(mirror_prefix);
    github::reset_cancel();
    match github::download_to_cache(&u, &d, &f, &m, "正在下载 MigotoStudio 更新包") {
        Ok(p) => to_c_json(ApiResponse::success(p.to_string_lossy().to_string())),
        Err(e) => to_c_json(ApiResponse::<()>::fail(e.to_string())),
    }
}
