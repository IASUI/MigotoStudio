fn main() {
    if std::env::var("CARGO_CFG_TARGET_OS").unwrap_or_default() == "windows" {
        let mut res = winres::WindowsResource::new();
        res.set_icon("MigotoStudio.ico");
        res.set("ProductName", "MigotoStudio");
        res.set("FileDescription", "MigotoStudio Launcher");
        let _ = res.compile();
    }
}
