#![windows_subsystem = "windows"]

use std::env;
use std::ffi::OsStr;
use std::os::windows::ffi::OsStrExt;
use std::path::Path;
use std::process::Command;

#[link(name = "user32")]
extern "system" {
    fn MessageBoxW(hwnd: isize, text: *const u16, caption: *const u16, utype: u32) -> i32;
    fn FindWindowW(class_name: *const u16, window_name: *const u16) -> isize;
    fn ShowWindow(hwnd: isize, cmd: i32) -> i32;
    fn SetForegroundWindow(hwnd: isize) -> i32;
}

#[link(name = "kernel32")]
extern "system" {
    fn CreateMutexW(attrs: isize, initial_owner: i32, name: *const u16) -> isize;
    fn GetLastError() -> u32;
}

fn to_wide(s: &str) -> Vec<u16> {
    OsStr::new(s).encode_wide().chain(std::iter::once(0)).collect()
}

fn show_error(msg: &str) {
    let t = to_wide(msg);
    let c = to_wide("MigotoStudio 启动提示");
    unsafe {
        MessageBoxW(0, t.as_ptr(), c.as_ptr(), 0x10);
    }
}

fn has_dotnet8_desktop(app_dir: &Path) -> bool {
    if app_dir.join("coreclr.dll").exists() {
        return true; // Standalone build
    }
    let root = env::var("ProgramFiles").unwrap_or_else(|_| r"C:\Program Files".into());
    let shared = Path::new(&root).join("dotnet").join("shared").join("Microsoft.WindowsDesktop.App");
    if let Ok(entries) = std::fs::read_dir(shared) {
        for e in entries.flatten() {
            if e.file_name().to_string_lossy().starts_with("8.") {
                return true;
            }
        }
    }
    false
}

fn main() {
    // Single-instance check
    let mutex_name = to_wide("Local\\MigotoStudio_SingleInstance_Mutex_v1");
    unsafe {
        let _h = CreateMutexW(0, 0, mutex_name.as_ptr());
        if GetLastError() == 183 {
            let title = to_wide("MigotoStudio");
            let hwnd = FindWindowW(std::ptr::null(), title.as_ptr());
            if hwnd != 0 {
                ShowWindow(hwnd, 9);
                SetForegroundWindow(hwnd);
            }
            return;
        }
    }

    let exe_dir = env::current_exe()
        .ok()
        .and_then(|p| p.parent().map(|d| d.to_path_buf()))
        .unwrap_or_else(|| env::current_dir().unwrap());

    let app_dir = exe_dir.join("app");
    let app_exe = app_dir.join("MigotoStudio.App.exe");

    if !app_exe.exists() {
        show_error("未找到主程序 app\\MigotoStudio.App.exe，请重新解压或安装 MigotoStudio。");
        return;
    }

    if !has_dotnet8_desktop(&app_dir) {
        show_error(
            "当前系统尚未安装 .NET 8 Desktop Runtime (x64)。\n\n\
             建议下载 MigotoStudio-Setup-win-x64.exe（自动补装运行库）或零依赖 Standalone 独立版！",
        );
        return;
    }

    let args: Vec<String> = env::args().skip(1).collect();
    if let Err(e) = Command::new(&app_exe).current_dir(&app_dir).args(&args).spawn() {
        show_error(&format!("启动 MigotoStudio 失败: {}", e));
    }
}
