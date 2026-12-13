<div align="center">

<img src="app-winui3/Assets/MigotoStudio.png" alt="MigotoStudio Logo" width="112" height="112" />

# MigotoStudio

**现代 Windows 11 原生 3Dmigoto & ShaderToggler 一键部署与游戏内无绿字毛玻璃控制台**

基于 **WinUI 3 (.NET 8)** + **Rust 原生内核** + **C++ DX11 毛玻璃覆层** 构建 · 自动适配 DX11 / UE4 / UE5 (DX12) · 绿色便携不写 C 盘

[![Release](https://img.shields.io/github/v/release/IASUI/MigotoStudio?style=flat-square&color=3B82F6&label=最新版本)](https://github.com/IASUI/MigotoStudio/releases/latest)
[![Build](https://img.shields.io/github/actions/workflow/status/IASUI/MigotoStudio/release.yml?branch=main&style=flat-square&label=构建状态)](https://github.com/IASUI/MigotoStudio/actions)
[![Platform](https://img.shields.io/badge/平台-Windows%2010%2F11%20x64-06B6D4?style=flat-square)](#下载与安装)
[![License](https://img.shields.io/github/license/IASUI/MigotoStudio?style=flat-square&color=8B5CF6&label=开源协议)](LICENSE)

[快速下载](#下载与安装) · [核心特性](#为什么选择-migotostudio) · [快速上手](#快速上手) · [上游开源致谢](#上游项目与开源致谢)

</div>

---

## ✨ 为什么选择 MigotoStudio？

原版 **3Dmigoto** 配置繁琐、容易与 ReShade / SpecialK 的 `d3d11.dll` 冲突，而且**不想看到满屏亮绿色调试字（`hunting=0`）时，排查切换和热重载功能也会被一并屏蔽**；遇到 **虚幻引擎（UE4/UE5）** 时还要手动去 `Binaries\Win64\*-Win64-Shipping.exe` 找真正主程序，DX12 更是无法直接运行 3Dmigoto。

**MigotoStudio** 把整套流程收敛为「拖入目录 → 自动选型一键部署 → 游戏内无绿字毛玻璃控制台一键保存与自动载入」：

| 特性 | 说明 |
| :--- | :--- |
| **🧠 自动引擎与双后端智能决策** | 自动解析 PE 头与导入表识别架构（x64/x86）与图形 API（DX11 / DX12 / Vulkan），识别虚幻引擎自动穿透定位 `Binaries\Win64\*-Win64-Shipping.exe`：**DX11 自动配 3Dmigoto + 毛玻璃面板**，**UE5 / DX12 / Vulkan 自动配 ReShade Full Add-on + ShaderToggler**，并支持虚幻一键 `-dx11` 启动。 |
| **🧊 游戏内半透明毛玻璃控制台（零绿字）** | 静默屏蔽原版亮绿色调试字（`hunting=2` + `show_warnings=0`），按 `Insert` 在画面右侧呼出 344px 窄幅实时高斯模糊毛玻璃侧栏：支持 **PS / VS / IB 实时切换排查 → 对比原画 → 一键永久隐藏并保存**、已保存规则开关、Mod 开关与立体 3D 调节，**下次启动游戏自动载入**。 |
| **🔗 自动 DLL 链式共存 & 无损卸载** | 检测到目录已有 `d3d11.dll`（如 ReShade / SpecialK）时自动备份并配置 `[System] proxy_d3d11` 链式加载，绝不暴力覆盖；卸载可一键安全还原。 |
| **📦 程序目录本地缓存（不写 C 盘）** | 所有核心组件包、配置与游戏库均保存在程序目录 `.\cache\` 与 `.\data\`，同版本只下一次，支持系统代理与镜像加速。 |
| **🎨 原生 WinUI 3 Fluent 体验** | Mica 云母材质与自适应标题栏，支持 Stable / Beta 双更新通道与安全自更新。 |

---

## 📥 下载与安装

前往 [**GitHub Releases**](https://github.com/IASUI/MigotoStudio/releases) 按需选择任意一种发行版（Windows 10 1809+ / Windows 11 x64）：

| 发行版本 | 文件名 | 运行库要求 | 适用人群 |
| :--- | :--- | :--- | :--- |
| **标准安装版（推荐）** | `MigotoStudio-Setup-win-x64.exe` | **自动检测并按需在线补装** | 大多数用户，免管理员安装、已装运行库自动跳过 |
| **零依赖独立绿色版** | `MigotoStudio-Standalone-win-x64.zip` | **无需任何系统运行库** | 干净系统、U 盘便携、解压双击直接运行 |
| **精简绿色版** | `MigotoStudio-Portable-win-x64.zip` | 需已装 .NET 8 Desktop + WinAppRuntime 1.7 | 已有运行库的极简便携用户（缺库启动自动中文引导） |

---

## 🚀 快速上手

1. **拖入游戏目录**：把游戏根目录（或主程序 `.exe`）拖进 MigotoStudio，顶部状态条会立即显示引擎、架构、图形 API 与推荐后端。
2. **一键部署**：点击右下角 **「一键部署 / 更新」**，自动下载缓存核心组件并配置无绿字模式。
3. **游戏内实时排查与自动载入**：
   - 进游戏后平时 **0 绿字、0 遮挡**；
   - 按 **`Insert`** 呼出右侧毛玻璃控制台 → 在「排查」里点 `上个 / 下个` 找到想隐藏的画面效果 → 点 **「永久隐藏并保存」**；
   - 规则自动写入游戏目录，**下次进游戏无需开面板自动生效**！

---

## 🙏 上游项目与开源致谢

- [bo3b/3Dmigoto](https://github.com/bo3b/3Dmigoto) — DirectX 11 Shader Modding & Stereoscopic Wrapper
- [FransBouma/ShaderToggler](https://github.com/FransBouma/ShaderToggler) — ReShade Add-on for DX11/DX12/Vulkan Shader Toggling
- [crosire/reshade](https://github.com/crosire/reshade) — Generic Post-Processing Injector
- [ocornut/imgui](https://github.com/ocornut/imgui) & [TsudaKageyu/minhook](https://github.com/TsudaKageyu/minhook) — In-Game Frosted Glass Overlay

## 📄 开源协议

本项目基于 [MIT License](LICENSE) 开源。
