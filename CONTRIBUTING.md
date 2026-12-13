# 参与贡献 MigotoStudio

欢迎提交 Issue 或 Pull Request 一起完善 **MigotoStudio**！

## 目录结构
- `core-rs/`：Rust 原生核心（PE/图形 API 与虚幻引擎检测、无损 `d3dx.ini` / `ShaderToggler.ini` 引擎、GitHub 缓存与一键部署）
- `overlay-cpp/`：轻量 C++ DX11 半透明毛玻璃游戏内可视化覆盖层 DLL（x64 / x86，基于 Dear ImGui + MinHook）
- `launcher-rs/`：Rust 零依赖入口启动器（单实例防多开 + 运行库预检）
- `app-winui3/`：Windows 11 原生 WinUI 3 (.NET 8) 桌面管理端
- `installer/`：Inno Setup 安装包配置

## 提交规范
- 遵循 [Conventional Commits](https://www.conventionalcommits.org/)（`feat:`、`fix:`、`refactor:`、`docs:`、`chore:`）。
- 请确保不提交任何本机绝对路径、个人游戏数据或缓存目录（`cache/`、`data/`）。
- 提交前请保证 `cargo test --release` 全部通过。
