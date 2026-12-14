using Microsoft.UI;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using Windows.ApplicationModel.DataTransfer;
using Windows.Graphics;
using Windows.Storage;
using Windows.Storage.Pickers;
using Windows.System;
using Windows.UI;
using WinRT.Interop;

namespace MigotoStudio;

public sealed partial class MainWindow : Window
{
    private const string RepoOwner = "IASUI";
    private const string RepoName = "MigotoStudio";
    private const int MinWindowWidth = 880;
    private const int MinWindowHeight = 620;

    private static string CurrentVersion
    {
        get
        {
            var infoVer = typeof(MainWindow).Assembly
                .GetCustomAttribute<AssemblyInformationalVersionAttribute>()?.InformationalVersion;
            if (!string.IsNullOrWhiteSpace(infoVer)) return infoVer.Split('+')[0].Trim();
            var v = typeof(MainWindow).Assembly.GetName().Version;
            return v is null ? "1.0.0" : $"{v.Major}.{v.Minor}.{v.Build}";
        }
    }

    private readonly string _installRoot;
    private readonly string _nativeDir;
    private string _cacheDir = "";
    private string _dataDir = "";
    private ResolvedStoragePaths _storagePaths = null!;
    private LocalStoreService _store = null!;

    private UserSettings _settings = new();
    private List<ManagedGameRecord> _gamesHistory = [];
    private GameInfoDto? _lastGameInfo;
    private GameConfigDto? _lastGameConfig;
    private List<HiddenRuleDto> _currentRules = [];
    private AppUpdateDto? _pendingAppUpdate;
    private bool _isBusy;
    private bool _isInitializing = true;

    private SubclassProc? _subclassProc;
    private const uint WM_GETMINMAXINFO = 0x0024;
    private const nuint MinSizeSubclassId = 2001;
    private delegate nint SubclassProc(nint hWnd, uint uMsg, nuint wParam, nint lParam, nuint uIdSubclass, nuint dwRefData);

    [StructLayout(LayoutKind.Sequential)]
    private struct POINT { public int X; public int Y; }

    [StructLayout(LayoutKind.Sequential)]
    private struct MINMAXINFO
    {
        public POINT ptReserved;
        public POINT ptMaxSize;
        public POINT ptMaxPosition;
        public POINT ptMinTrackSize;
        public POINT ptMaxTrackSize;
    }

    [DllImport("comctl32.dll", SetLastError = true)]
    private static extern bool SetWindowSubclass(nint hWnd, SubclassProc pfnSubclass, nuint uIdSubclass, nuint dwRefData);

    [DllImport("comctl32.dll")]
    private static extern nint DefSubclassProc(nint hWnd, uint uMsg, nuint wParam, nint lParam);

    [DllImport("user32.dll")]
    private static extern uint GetDpiForWindow(nint hWnd);

    public MainWindow()
    {
        this.InitializeComponent();

        _installRoot = ResolveInstallRoot();
        _nativeDir = Path.Combine(_installRoot, "native");
        ApplyResolvedStoragePaths(autoMigrateLegacy: true);

        VersionBadge.Text = $"v{CurrentVersion}";
        AboutTitleText.Text = $"MigotoStudio v{CurrentVersion}";

        LoadLocalState();
        ConfigureWindowChrome();
        ApplyThemeFromSettings();
        SetUserStatus("info", "准备就绪", "拖入任意 DX11 / 虚幻引擎游戏目录即可自动识别",
            "→ 支持自动穿透定位虚幻引擎 Binaries\\Win64\\*-Shipping.exe",
            "→ DX11 自动匹配 3Dmigoto + 毛玻璃面板；DX12/UE5 自动匹配 ShaderToggler",
            "→ 进游戏按 Insert 呼出无绿字控制台，保存后下次自动载入");
        _isInitializing = false;

        RootGrid.ActualThemeChanged += (_, _) => SyncTitleBarColors();
        SyncTitleBarColors();
        SelfUpdateService.CleanupResidualUpdateTemp(_cacheDir);
        SelfUpdateService.SyncInstalledAppRegistryVersion(CurrentVersion);

        NativeCore.EnableProgressCallback();
        NativeCore.ProgressChanged += OnNativeProgressChanged;
        this.Closed += (_, _) =>
        {
            NativeCore.ProgressChanged -= OnNativeProgressChanged;
            SaveWindowSizeIfNormal();
        };

        _ = RefreshCacheInfoAsync();
        RenderGamesHistory();
        _ = RefreshDeploymentHistoryAsync();
        _ = CheckAppUpdateAsync(silentIfLatest: true);
    }

    private static string ResolveInstallRoot()
    {
        var baseDir = AppContext.BaseDirectory.TrimEnd('\\', '/');
        var parent = Directory.GetParent(baseDir)?.FullName;
        if (parent is not null && (File.Exists(Path.Combine(parent, "MigotoStudio.exe")) || Directory.Exists(Path.Combine(parent, "native"))))
            return parent;
        return baseDir;
    }

    private void SaveWindowSizeIfNormal()
    {
        try
        {
            if (this.AppWindow.Presenter is OverlappedPresenter op && op.State == OverlappedPresenterState.Restored)
            {
                var sz = this.AppWindow.Size;
                if (sz.Width >= MinWindowWidth && sz.Height >= MinWindowHeight)
                {
                    _settings.WindowWidth = sz.Width;
                    _settings.WindowHeight = sz.Height;
                    _store.SaveSettings(_settings);
                }
            }
        }
        catch { }
    }

    private void ConfigureWindowChrome()
    {
        this.ExtendsContentIntoTitleBar = true;
        this.SetTitleBar(AppTitleBar);
        if (AppWindowTitleBar.IsCustomizationSupported())
        {
            var tb = this.AppWindow.TitleBar;
            tb.ExtendsContentIntoTitleBar = true;
            tb.PreferredHeightOption = TitleBarHeightOption.Standard;
            tb.ButtonBackgroundColor = Colors.Transparent;
            tb.ButtonInactiveBackgroundColor = Colors.Transparent;
        }

        int w = Math.Max(MinWindowWidth, _settings.WindowWidth > 0 ? _settings.WindowWidth : 1140);
        int h = Math.Max(MinWindowHeight, _settings.WindowHeight > 0 ? _settings.WindowHeight : 750);
        this.AppWindow.Resize(new SizeInt32(w, h));
        InstallMinWindowSizeHook();

        var icoPath = Path.Combine(AppContext.BaseDirectory, "Assets", "MigotoStudio.ico");
        if (File.Exists(icoPath)) this.AppWindow.SetIcon(icoPath);

        var pngPath = Path.Combine(AppContext.BaseDirectory, "Assets", "MigotoStudio.png");
        if (File.Exists(pngPath))
        {
            var bmp = new BitmapImage(new Uri(pngPath));
            TitleBarIcon.Source = bmp;
            AboutIcon.Source = bmp;
        }
    }

    private void InstallMinWindowSizeHook()
    {
        try
        {
            nint hwnd = WindowNative.GetWindowHandle(this);
            if (hwnd == 0) return;
            _subclassProc = (hWnd, uMsg, wParam, lParam, _, _) =>
            {
                if (uMsg == WM_GETMINMAXINFO && lParam != 0)
                {
                    uint dpi = GetDpiForWindow(hWnd);
                    double scale = dpi > 0 ? dpi / 96.0 : 1.0;
                    var mmi = Marshal.PtrToStructure<MINMAXINFO>(lParam);
                    mmi.ptMinTrackSize.X = (int)Math.Ceiling(MinWindowWidth * scale);
                    mmi.ptMinTrackSize.Y = (int)Math.Ceiling(MinWindowHeight * scale);
                    Marshal.StructureToPtr(mmi, lParam, true);
                    return 0;
                }
                return DefSubclassProc(hWnd, uMsg, wParam, lParam);
            };
            SetWindowSubclass(hwnd, _subclassProc, MinSizeSubclassId, 0);
        }
        catch { }
    }

    private void SyncTitleBarColors()
    {
        if (!AppWindowTitleBar.IsCustomizationSupported()) return;
        var tb = this.AppWindow.TitleBar;
        bool isDark = RootGrid.ActualTheme == ElementTheme.Dark;
        tb.ButtonBackgroundColor = Colors.Transparent;
        tb.ButtonInactiveBackgroundColor = Colors.Transparent;
        var fg = isDark ? Colors.White : Color.FromArgb(255, 26, 26, 26);
        tb.ButtonForegroundColor = fg;
        tb.ButtonHoverForegroundColor = fg;
        tb.ButtonPressedForegroundColor = fg;
        tb.ButtonHoverBackgroundColor = isDark ? Color.FromArgb(24, 255, 255, 255) : Color.FromArgb(16, 0, 0, 0);
        tb.ButtonPressedBackgroundColor = isDark ? Color.FromArgb(42, 255, 255, 255) : Color.FromArgb(32, 0, 0, 0);
        tb.ButtonInactiveForegroundColor = isDark ? Color.FromArgb(140, 255, 255, 255) : Color.FromArgb(140, 26, 26, 26);
    }

    private void MainNav_SelectionChanged(NavigationView sender, NavigationViewSelectionChangedEventArgs args)
    {
        if (args.SelectedItem is not NavigationViewItem item) return;
        var tag = item.Tag?.ToString();
        DeployPage.Visibility = tag == "deploy" ? Visibility.Visible : Visibility.Collapsed;
        RulesPage.Visibility = tag == "rules" ? Visibility.Visible : Visibility.Collapsed;
        CachePage.Visibility = tag == "cache" ? Visibility.Visible : Visibility.Collapsed;
        SettingsPage.Visibility = tag == "settings" ? Visibility.Visible : Visibility.Collapsed;
    }

    private void OpenCachePage_Click(object sender, RoutedEventArgs e) => MainNav.SelectedItem = NavCacheItem;

    // ==================== 拖拽与目录识别 ====================
    private void RootGrid_DragOver(object sender, DragEventArgs e)
    {
        if (e.DataView.Contains(StandardDataFormats.StorageItems))
            e.AcceptedOperation = DataPackageOperation.Copy;
    }

    private async void RootGrid_Drop(object sender, DragEventArgs e)
    {
        if (!e.DataView.Contains(StandardDataFormats.StorageItems)) return;
        var items = await e.DataView.GetStorageItemsAsync();
        var first = items.FirstOrDefault();
        if (first is null) return;
        MainNav.SelectedItem = NavDeployItem;
        GameDirBox.Text = first.Path;
        await RunDetectAsync(first.Path);
    }

    private async void PickFolder_Click(object sender, RoutedEventArgs e)
    {
        var picker = new FolderPicker { SuggestedStartLocation = PickerLocationId.ComputerFolder };
        picker.FileTypeFilter.Add("*");
        InitializeWithWindow.Initialize(picker, WindowNative.GetWindowHandle(this));
        var folder = await picker.PickSingleFolderAsync();
        if (folder is null) return;
        GameDirBox.Text = folder.Path;
        await RunDetectAsync(folder.Path);
    }

    private async void Detect_Click(object sender, RoutedEventArgs e) => await RunDetectAsync(GameDirBox.Text);

    private async void GameDirBox_KeyDown(object sender, KeyRoutedEventArgs e)
    {
        if (e.Key == VirtualKey.Enter) await RunDetectAsync(GameDirBox.Text);
    }

    private async Task RunDetectAsync(string rawPath)
    {
        if (string.IsNullOrWhiteSpace(rawPath)) return;
        try
        {
            var res = await Task.Run(() => NativeCore.DetectGame(rawPath));
            if (!res.Ok || res.Data is null)
            {
                _lastGameInfo = null;
                DetectBar.IsOpen = true;
                DetectBar.Severity = InfoBarSeverity.Error;
                DetectBar.Title = "识别失败";
                DetectBar.Message = res.Error ?? "未知错误";
                SetUserStatus("error", "识别失败", res.Error ?? "", $"✕ {res.Error ?? "未知错误"}");
                return;
            }

            var info = res.Data;
            _lastGameInfo = info;
            StatApiArchText.Text = $"{info.GraphicsApi} · {info.Arch}";
            bool isDeployed = IsDeployed(info);
            var deployedText = info.Has3DMigoto
                ? "3Dmigoto 已装"
                : (info.HasOverlay ? "原生 DX12 面板已装" : (info.HasShaderToggler ? "ShaderToggler 已装" : "未部署"));
            StatCoreText.Text = $"{info.Engine} · {deployedText}";
            StatOverlayText.Text = info.HasOverlay ? "毛玻璃面板 · 已装" : (info.Has3DMigoto ? "静默无绿字" : "待部署");
            StatConflictText.Text = info.HasD3d11Conflict
                ? "检测到冲突(自动链式)"
                : $"{info.HiddenRuleCount} 规则 · {info.ModCount} Mod";

            RecommendHintText.Text = info.RecommendationReason;
            DetectBar.IsOpen = true;
            DetectBar.Severity = info.HasD3d11Conflict ? InfoBarSeverity.Warning : InfoBarSeverity.Success;
            DetectBar.Title = $"已识别 {info.Engine} 游戏（{info.GraphicsApi} · {info.Arch}）";
            DetectBar.Message = info.ConflictNote ?? info.RecommendationReason;

            UpdateQuickButtons(info);
            UpsertGameHistory(info);
            await LoadGameConfigAsync(info.TargetDir);

            var gameName = Path.GetFileName(info.InputDir.TrimEnd('\\', '/'));
            SetUserStatus(
                isDeployed ? "success" : "info",
                $"已识别 · {gameName}",
                $"目标主程序：{info.ExeName ?? "未定位"}（{info.GraphicsApi} · {info.Arch}）",
                $"✓ 引擎与接口：{info.Engine} · {info.GraphicsApi} ({info.Arch})",
                $"✓ 推荐方案：{info.RecommendationReason}",
                isDeployed
                    ? "→ 点上方「启动游戏」，进游戏按 Insert 呼出无绿字毛玻璃控制台"
                    : "→ 点击右下角蓝色「一键部署 / 更新」即可完成全自动配置"
            );
            AppendLog($"识别完成: {info.TargetDir} -> {info.Engine} {info.GraphicsApi} ({info.Arch}), 推荐={info.RecommendedBackend}");
        }
        catch (Exception ex)
        {
            AppendLog($"识别异常: {ex.Message}");
        }
    }

    private async Task LoadGameConfigAsync(string dir)
    {
        var res = await Task.Run(() => NativeCore.ReadGameConfig(dir));
        if (!res.Ok || res.Data is null) return;
        _lastGameConfig = res.Data;
        _currentRules = res.Data.Profile.HiddenRules ?? [];

        _isInitializing = true;
        EnableOverlayToggle.IsOn = res.Data.Profile.Enabled;
        AutoLoadToggle.IsOn = res.Data.Profile.AutoLoadOnStart;
        GlassOpacitySlider.Value = Math.Round(res.Data.Profile.GlassOpacity * 100);
        GlassBlurSlider.Value = Math.Round(res.Data.Profile.GlassBlur);
        GlassOpacityLabel.Text = $"背景透明度：{GlassOpacitySlider.Value:F0}%";
        GlassBlurLabel.Text = $"高斯模糊强度：{GlassBlurSlider.Value:F0} px";
        _isInitializing = false;

        RulesSubtitleText.Text = $"当前游戏目录：{res.Data.TargetDir}";
        RenderHiddenRules();
        RenderMods(res.Data.Mods ?? []);
    }

    private DeployRequestDto BuildDeployRequest(string dir)
    {
        var backend = BackendModeBox.SelectedIndex switch
        {
            1 => "3dmigoto",
            2 => "dx12_overlay",
            3 => "shadertoggler",
            _ => "auto"
        };
        return new DeployRequestDto(
            GameDir: dir,
            BackendMode: backend,
            EnableOverlay: EnableOverlayToggle.IsOn,
            HideGreenText: true,
            AutoLoadProfile: AutoLoadToggle.IsOn,
            ToggleHotkey: HotkeyBox.SelectedItem?.ToString() ?? "Insert",
            ForceReinstall: ForceReinstallCheck.IsChecked == true,
            ForceDx11Unreal: ForceDx11UnrealCheck.IsChecked == true,
            MirrorPrefix: MirrorBox.Text?.Trim() ?? "",
            CacheDir: _cacheDir,
            NativeDir: _nativeDir,
            GlassOpacity: (float)(GlassOpacitySlider.Value / 100.0),
            GlassBlur: (float)GlassBlurSlider.Value,
            StereoEnabled: _lastGameConfig?.Profile.StereoEnabled ?? false,
            StereoMode: _lastGameConfig?.Profile.StereoMode ?? "auto",
            Separation: _lastGameConfig?.Profile.Separation ?? 20f,
            Convergence: _lastGameConfig?.Profile.Convergence ?? 1f,
            HiddenRules: _currentRules,
            ExtraIniEntries: []
        );
    }

    private async void Deploy_Click(object sender, RoutedEventArgs e)
    {
        var dir = GameDirBox.Text.Trim();
        if (string.IsNullOrEmpty(dir)) return;
        SetBusy(true, "正在下载缓存并部署核心组件...");
        try
        {
            var req = BuildDeployRequest(dir);
            var res = await Task.Run(() => NativeCore.Deploy(req));
            if (res.Ok)
            {
                AppendLog(res.Data ?? "部署成功");
                await RunDetectAsync(dir);
                SetUserStatus("success", "部署成功！", $"完成时间 {DateTime.Now:HH:mm:ss}",
                    $"✓ {(res.Data ?? "部署完成").Split('\n')[0]}",
                    "✓ 已配置无绿字静默模式与启动自动载入",
                    "→ 点击「启动游戏」，进游戏按 Insert 呼出毛玻璃控制台");
            }
            else
            {
                AppendLog($"部署失败: {res.Error}");
                SetUserStatus("error", "部署失败", res.Error ?? "", $"✕ {res.Error}");
            }
        }
        finally
        {
            SetBusy(false);
            await RefreshCacheInfoAsync();
        }
    }

    private async void SaveConfigOnly_Click(object sender, RoutedEventArgs e)
    {
        var dir = GameDirBox.Text.Trim();
        if (string.IsNullOrEmpty(dir)) return;
        var req = BuildDeployRequest(dir);
        var res = await Task.Run(() => NativeCore.SaveConfigOnly(req));
        if (res.Ok)
        {
            AppendLog(res.Data ?? "配置已保存");
            SetUserStatus("success", "配置与规则已保存", $"保存时间 {DateTime.Now:HH:mm:ss}",
                $"✓ {res.Data}", "→ 若游戏运行中，切回游戏按 F10 立即热重载");
            await LoadGameConfigAsync(_lastGameInfo?.TargetDir ?? dir);
        }
        else
        {
            AppendLog($"保存失败: {res.Error}");
        }
    }

    private async void Uninstall_Click(object sender, RoutedEventArgs e)
    {
        var dir = GameDirBox.Text.Trim();
        if (string.IsNullOrEmpty(dir)) return;
        try
        {
            var keepCheck = new CheckBox { Content = "保留 Mods 目录与已保存的隐藏规则", IsChecked = true };
            var dlg = new ContentDialog
            {
                Title = "确认卸载并还原游戏目录？",
                Content = keepCheck,
                PrimaryButtonText = "确认卸载",
                CloseButtonText = "取消",
                DefaultButton = ContentDialogButton.Close,
                XamlRoot = this.Content.XamlRoot
            };
            if (await dlg.ShowAsync() != ContentDialogResult.Primary) return;

            bool keepModsAndRules = keepCheck.IsChecked == true;
            SetBusy(true, "正在卸载注入文件并还原游戏目录...");
            var res = await Task.Run(() => NativeCore.Uninstall(new UninstallRequestDto(dir, keepModsAndRules)));
            if (res.Ok)
            {
                AppendLog(res.Data ?? "已卸载还原。");
                SetUserStatus("success", "卸载还原完成", $"完成时间 {DateTime.Now:HH:mm:ss}",
                    $"✓ {res.Data ?? "已清理核心注入文件"}");
            }
            else
            {
                AppendLog($"卸载失败: {res.Error}");
                SetUserStatus("error", "卸载失败", res.Error ?? "", $"✕ {res.Error ?? "未知错误"}");
            }
            await RunDetectAsync(dir);
        }
        catch (Exception ex)
        {
            AppendLog($"卸载过程异常: {ex.Message}");
            SetUserStatus("error", "卸载异常", ex.Message, $"✕ {ex.Message}");
        }
        finally
        {
            SetBusy(false);
        }
    }

    // ==================== 规则与 Mod 页面 ====================
    private async void AddRule_Click(object sender, RoutedEventArgs e)
    {
        if (_lastGameInfo is null) return;
        var hash = NewRuleHashBox.Text.Trim();
        if (string.IsNullOrEmpty(hash)) return;
        var kind = NewRuleKindBox.SelectedItem?.ToString() ?? "PS";
        var name = string.IsNullOrWhiteSpace(NewRuleNameBox.Text) ? $"隐藏规则 #{_currentRules.Count + 1}" : NewRuleNameBox.Text.Trim();
        _currentRules.Insert(0, new HiddenRuleDto(DateTimeOffset.UtcNow.ToUnixTimeMilliseconds().ToString(), name, kind, hash, true));
        NewRuleHashBox.Text = "";
        NewRuleNameBox.Text = "";
        RenderHiddenRules();
        var res = await Task.Run(() => NativeCore.SaveConfigOnly(BuildDeployRequest(_lastGameInfo.TargetDir)));
        if (res.Ok) AppendLog($"已添加隐藏规则: {name} ({kind} · {hash})");
    }

    private static Border MakePill(string text, Color bg, Color fg)
    {
        return new Border
        {
            Background = new SolidColorBrush(bg),
            CornerRadius = new CornerRadius(10),
            Padding = new Thickness(8, 1, 8, 1),
            VerticalAlignment = VerticalAlignment.Center,
            Child = new TextBlock
            {
                Text = text,
                FontSize = 11,
                FontWeight = Microsoft.UI.Text.FontWeights.SemiBold,
                Foreground = new SolidColorBrush(fg)
            }
        };
    }

    private void RenderHiddenRules()
    {
        HiddenRulesListPanel.Children.Clear();
        if (_currentRules.Count == 0)
        {
            HiddenRulesListPanel.Children.Add(new TextBlock { Text = "暂无隐藏规则。可在游戏内按 Insert 排查保存，或在上方手动添加。", FontSize = 12, Opacity = 0.65 });
            return;
        }

        for (int i = 0; i < _currentRules.Count; i++)
        {
            int idx = i;
            var r = _currentRules[i];
            var row = new Border { Background = (Brush)Application.Current.Resources["SubtleFillColorSecondaryBrush"], CornerRadius = new CornerRadius(8), Padding = new Thickness(12, 9, 12, 9) };
            var g = new Grid { ColumnSpacing = 10 };
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });

            var (bg, fg) = r.Kind.ToUpperInvariant() switch
            {
                "VS" => (Color.FromArgb(36, 139, 92, 246), Color.FromArgb(255, 167, 139, 250)),
                "IB" => (Color.FromArgb(36, 245, 158, 11), Color.FromArgb(255, 251, 191, 36)),
                _ => (Color.FromArgb(36, 59, 130, 246), Color.FromArgb(255, 96, 165, 250))
            };

            var left = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, VerticalAlignment = VerticalAlignment.Center };
            left.Children.Add(MakePill(r.Kind, bg, fg));
            left.Children.Add(new TextBlock { Text = r.Name, FontSize = 13, FontWeight = Microsoft.UI.Text.FontWeights.SemiBold, VerticalAlignment = VerticalAlignment.Center });
            left.Children.Add(new TextBlock { Text = r.Hash, FontSize = 11, FontFamily = new FontFamily("Consolas"), Opacity = 0.65, VerticalAlignment = VerticalAlignment.Center });

            var sw = new ToggleSwitch { IsOn = r.Enabled, OnContent = "生效", OffContent = "停用", MinWidth = 0 };
            sw.Toggled += async (_, _) =>
            {
                _currentRules[idx] = r with { Enabled = sw.IsOn };
                if (_lastGameInfo is not null) await Task.Run(() => NativeCore.SaveConfigOnly(BuildDeployRequest(_lastGameInfo.TargetDir)));
            };

            var del = new Button { Content = "删除", Padding = new Thickness(10, 4, 10, 4) };
            del.Click += async (_, _) =>
            {
                _currentRules.RemoveAt(idx);
                RenderHiddenRules();
                if (_lastGameInfo is not null) await Task.Run(() => NativeCore.SaveConfigOnly(BuildDeployRequest(_lastGameInfo.TargetDir)));
            };

            Grid.SetColumn(sw, 1);
            Grid.SetColumn(del, 2);
            g.Children.Add(left); g.Children.Add(sw); g.Children.Add(del);
            row.Child = g;
            HiddenRulesListPanel.Children.Add(row);
        }
    }

    private void RenderMods(List<ModEntryDto> mods)
    {
        ModsListPanel.Children.Clear();
        if (mods.Count == 0)
        {
            ModsListPanel.Children.Add(new TextBlock { Text = "Mods 目录暂无第三方扩展包。", FontSize = 12, Opacity = 0.65 });
            return;
        }
        foreach (var m in mods)
        {
            var row = new Border { Background = (Brush)Application.Current.Resources["SubtleFillColorSecondaryBrush"], CornerRadius = new CornerRadius(8), Padding = new Thickness(12, 9, 12, 9) };
            var g = new Grid { ColumnSpacing = 10 };
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });

            var badge = new Border
            {
                Width = 28,
                Height = 28,
                CornerRadius = new CornerRadius(6),
                Background = new SolidColorBrush(m.Enabled ? Color.FromArgb(36, 139, 92, 246) : Color.FromArgb(24, 148, 163, 184)),
                Child = new FontIcon
                {
                    FontFamily = (FontFamily)Application.Current.Resources["SymbolThemeFontFamily"],
                    Glyph = "\uE74C",
                    FontSize = 13,
                    Foreground = new SolidColorBrush(m.Enabled ? Color.FromArgb(255, 167, 139, 250) : Color.FromArgb(255, 148, 163, 184))
                }
            };
            var nameTb = new TextBlock { Text = m.Name, FontSize = 13, FontWeight = Microsoft.UI.Text.FontWeights.SemiBold, VerticalAlignment = VerticalAlignment.Center };
            var sw = new ToggleSwitch { IsOn = m.Enabled, OnContent = "启用", OffContent = "禁用", MinWidth = 0 };
            sw.Toggled += async (_, _) =>
            {
                if (_lastGameInfo is not null)
                {
                    await Task.Run(() => NativeCore.ToggleMod(_lastGameInfo.TargetDir, m.RelPath, sw.IsOn));
                    await LoadGameConfigAsync(_lastGameInfo.TargetDir);
                }
            };
            Grid.SetColumn(nameTb, 1);
            Grid.SetColumn(sw, 2);
            g.Children.Add(badge); g.Children.Add(nameTb); g.Children.Add(sw);
            row.Child = g;
            ModsListPanel.Children.Add(row);
        }
    }

    private void GlassSlider_ValueChanged(object sender, Microsoft.UI.Xaml.Controls.Primitives.RangeBaseValueChangedEventArgs e)
    {
        if (_isInitializing) return;
        if (GlassOpacityLabel is not null) GlassOpacityLabel.Text = $"背景透明度：{GlassOpacitySlider.Value:F0}%";
        if (GlassBlurLabel is not null) GlassBlurLabel.Text = $"高斯模糊强度：{GlassBlurSlider.Value:F0} px";
    }

    // ==================== 缓存与游戏库 ====================
    private async Task RefreshCacheInfoAsync()
    {
        var res = await Task.Run(() => NativeCore.ListCache(_cacheDir));
        if (!res.Ok || res.Data is null) return;
        var d = res.Data;
        CachePathText.Text = d.CacheDir;
        KpiCacheCount.Text = $"{d.FileCount} 个";
        KpiCacheSize.Text = FormatBytes(d.TotalBytes);
        DeployCacheSummaryText.Text = d.FileCount > 0 ? $"本地缓存: {d.FileCount} 包 · {FormatBytes(d.TotalBytes)}" : "本地缓存: 暂无";
        CacheFilesList.Children.Clear();
        if (d.Files.Count == 0)
        {
            CacheFilesList.Children.Add(new TextBlock { Text = "首次部署后核心组件包会自动缓存在此处，二次部署秒装。", FontSize = 12, Opacity = 0.65 });
            return;
        }
        foreach (var f in d.Files)
        {
            var row = new Border { Background = (Brush)Application.Current.Resources["SubtleFillColorSecondaryBrush"], CornerRadius = new CornerRadius(8), Padding = new Thickness(12, 9, 12, 9) };
            var g = new Grid { ColumnSpacing = 10 };
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            g.Children.Add(new FontIcon { FontFamily = (FontFamily)Application.Current.Resources["SymbolThemeFontFamily"], Glyph = "\uF012", FontSize = 15, Foreground = new SolidColorBrush(Color.FromArgb(255, 96, 165, 250)), VerticalAlignment = VerticalAlignment.Center });
            var nameTb = new TextBlock { Text = f.Name, FontSize = 13, VerticalAlignment = VerticalAlignment.Center, TextTrimming = TextTrimming.CharacterEllipsis };
            var szPill = MakePill(FormatBytes(f.SizeBytes), Color.FromArgb(30, 59, 130, 246), Color.FromArgb(255, 96, 165, 250));
            Grid.SetColumn(nameTb, 1);
            Grid.SetColumn(szPill, 2);
            g.Children.Add(nameTb); g.Children.Add(szPill);
            row.Child = g;
            CacheFilesList.Children.Add(row);
        }
    }

    private async void RefreshCache_Click(object sender, RoutedEventArgs e) => await RefreshCacheInfoAsync();
    private void OpenCacheDir_Click(object sender, RoutedEventArgs e)
    {
        var p = Path.Combine(_cacheDir, "packages");
        try { Directory.CreateDirectory(p); } catch { }
        OpenInExplorer(p);
    }

    private async void ClearCache_Click(object sender, RoutedEventArgs e)
    {
        await Task.Run(() => NativeCore.ClearCache(_cacheDir));
        await RefreshCacheInfoAsync();
    }

    private static bool IsDeployed(GameInfoDto info) =>
        info.Has3DMigoto || info.HasShaderToggler || info.HasOverlay;

    private async Task RefreshDeploymentHistoryAsync()
    {
        // Recheck existing records without changing their order or last-use time.
        var snapshot = _gamesHistory.ToArray();
        var states = await Task.Run(() => snapshot.Select(game =>
        {
            try
            {
                if (!Directory.Exists(game.TargetDir)) return (bool?)null;
                var result = NativeCore.DetectGame(game.TargetDir);
                if (result.Ok && result.Data is { } data &&
                    string.Equals(game.TargetDir, data.TargetDir, StringComparison.OrdinalIgnoreCase))
                    return IsDeployed(data);
            }
            catch (Exception ex) { System.Diagnostics.Debug.WriteLine(ex); }
            return null;
        }).ToArray());
        bool changed = false;
        for (int i = 0; i < snapshot.Length; i++)
        {
            var game = snapshot[i];
            if (states[i] is not bool status || status == game.Deployed || !_gamesHistory.Contains(game)) continue;
            game.Deployed = status;
            changed = true;
        }
        if (changed)
        {
            _store.SaveGamesHistory(_gamesHistory);
            RenderGamesHistory();
        }
    }

    private void UpsertGameHistory(GameInfoDto info)
    {
        var name = Path.GetFileName(info.InputDir.TrimEnd('\\', '/'));
        if (string.IsNullOrWhiteSpace(name)) name = info.ExeName ?? info.TargetDir;
        _gamesHistory.RemoveAll(g => string.Equals(g.TargetDir, info.TargetDir, StringComparison.OrdinalIgnoreCase));
        _gamesHistory.Insert(0, new ManagedGameRecord
        {
            InputDir = info.InputDir,
            TargetDir = info.TargetDir,
            DisplayName = name,
            ExeName = info.ExeName ?? "",
            Engine = info.Engine,
            GraphicsApi = info.GraphicsApi,
            Arch = info.Arch,
            Backend = info.RecommendedBackend,
            Deployed = IsDeployed(info),
            LastUpdated = DateTime.Now.ToString("yyyy-MM-dd HH:mm")
        });
        if (_gamesHistory.Count > 20) _gamesHistory = _gamesHistory.Take(20).ToList();
        _store.SaveGamesHistory(_gamesHistory);
        RenderGamesHistory();
    }

    private void RenderGamesHistory()
    {
        KpiGameCount.Text = $"{_gamesHistory.Count} 款";
        GamesHistoryList.Children.Clear();
        if (_gamesHistory.Count == 0)
        {
            GamesHistoryList.Children.Add(new TextBlock { Text = "暂无游戏记录，在工作台识别任意游戏后自动保存。", FontSize = 12, Opacity = 0.65 });
            return;
        }
        foreach (var item in _gamesHistory.ToList())
        {
            var card = new Border { Background = (Brush)Application.Current.Resources["SubtleFillColorSecondaryBrush"], CornerRadius = new CornerRadius(8), Padding = new Thickness(12, 10, 12, 10) };
            var g = new Grid { ColumnSpacing = 12 };
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });

            var gameIcon = new Border
            {
                Width = 36,
                Height = 36,
                CornerRadius = new CornerRadius(8),
                Background = new SolidColorBrush(item.Deployed ? Color.FromArgb(36, 16, 185, 129) : Color.FromArgb(36, 59, 130, 246)),
                VerticalAlignment = VerticalAlignment.Center,
                Child = new FontIcon
                {
                    FontFamily = (FontFamily)Application.Current.Resources["SymbolThemeFontFamily"],
                    Glyph = "\uE7FC",
                    FontSize = 16,
                    Foreground = new SolidColorBrush(item.Deployed ? Color.FromArgb(255, 52, 211, 153) : Color.FromArgb(255, 96, 165, 250))
                }
            };

            var mid = new StackPanel { Spacing = 4, VerticalAlignment = VerticalAlignment.Center };
            var titleRow = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6 };
            titleRow.Children.Add(new TextBlock { Text = item.DisplayName, FontSize = 14, FontWeight = Microsoft.UI.Text.FontWeights.SemiBold, VerticalAlignment = VerticalAlignment.Center });
            titleRow.Children.Add(MakePill(item.Engine, Color.FromArgb(36, 59, 130, 246), Color.FromArgb(255, 96, 165, 250)));
            titleRow.Children.Add(MakePill($"{item.GraphicsApi} · {item.Arch}", Color.FromArgb(36, 6, 182, 212), Color.FromArgb(255, 34, 211, 238)));
            titleRow.Children.Add(item.Deployed
                ? MakePill("已部署", Color.FromArgb(36, 16, 185, 129), Color.FromArgb(255, 52, 211, 153))
                : MakePill("未部署", Color.FromArgb(36, 245, 158, 11), Color.FromArgb(255, 251, 191, 36)));
            mid.Children.Add(titleRow);
            mid.Children.Add(new TextBlock { Text = $"{item.TargetDir}  ·  {item.LastUpdated}", FontSize = 11, Opacity = 0.65, TextTrimming = TextTrimming.CharacterEllipsis });

            var acts = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 6, VerticalAlignment = VerticalAlignment.Center };
            var loadBtn = new Button { Content = "载入", Padding = new Thickness(11, 5, 11, 5) };
            loadBtn.Click += async (_, _) => { MainNav.SelectedItem = NavDeployItem; GameDirBox.Text = item.InputDir; await RunDetectAsync(item.InputDir); };
            var launchBtn = new Button { Content = "启动", Padding = new Thickness(10, 5, 10, 5) };
            launchBtn.IsEnabled = !string.IsNullOrWhiteSpace(item.ExeName) && File.Exists(Path.Combine(item.TargetDir, item.ExeName));
            launchBtn.Click += (_, _) =>
            {
                var full = Path.Combine(item.TargetDir, item.ExeName);
                if (File.Exists(full)) try { Process.Start(new ProcessStartInfo { FileName = full, WorkingDirectory = item.TargetDir, UseShellExecute = true }); } catch { }
            };
            var openBtn = new Button { Content = "目录", Padding = new Thickness(10, 5, 10, 5) };
            openBtn.Click += (_, _) => OpenInExplorer(item.TargetDir);
            var delBtn = new Button { Content = "移除", Padding = new Thickness(10, 5, 10, 5) };
            delBtn.Click += (_, _) => { _gamesHistory.RemoveAll(x => x.TargetDir == item.TargetDir); _store.SaveGamesHistory(_gamesHistory); RenderGamesHistory(); };
            acts.Children.Add(loadBtn); acts.Children.Add(launchBtn); acts.Children.Add(openBtn); acts.Children.Add(delBtn);

            Grid.SetColumn(mid, 1);
            Grid.SetColumn(acts, 2);
            g.Children.Add(gameIcon); g.Children.Add(mid); g.Children.Add(acts);
            card.Child = g;
            GamesHistoryList.Children.Add(card);
        }
    }

    private void ClearGamesHistory_Click(object sender, RoutedEventArgs e)
    {
        _gamesHistory.Clear();
        _store.SaveGamesHistory(_gamesHistory);
        RenderGamesHistory();
    }

    // ==================== 快捷操作、自更新与设置 ====================
    private void UpdateQuickButtons(GameInfoDto? info)
    {
        bool ok = info is not null && Directory.Exists(info.TargetDir);
        LaunchGameBtn.IsEnabled = ok && !string.IsNullOrEmpty(info?.ExeName) && File.Exists(Path.Combine(info.TargetDir, info.ExeName));
        OpenGameDirBtn.IsEnabled = ok;
        OpenModsDirBtn.IsEnabled = ok;
        OpenConfigBtn.IsEnabled = ok && !string.IsNullOrEmpty(info?.ConfigPath) && File.Exists(info.ConfigPath);
    }

    private void LaunchGame_Click(object sender, RoutedEventArgs e)
    {
        if (_lastGameInfo is null || string.IsNullOrEmpty(_lastGameInfo.ExeName)) return;
        var full = Path.Combine(_lastGameInfo.TargetDir, _lastGameInfo.ExeName);
        if (!File.Exists(full)) return;
        var args = (ForceDx11UnrealCheck.IsChecked == true && _lastGameInfo.Engine == "Unreal") ? "-dx11" : "";
        try { Process.Start(new ProcessStartInfo { FileName = full, Arguments = args, WorkingDirectory = _lastGameInfo.TargetDir, UseShellExecute = true }); } catch { }
    }

    private void OpenGameDir_Click(object sender, RoutedEventArgs e) { if (_lastGameInfo is not null) OpenInExplorer(_lastGameInfo.TargetDir); }
    private void OpenModsDir_Click(object sender, RoutedEventArgs e)
    {
        if (_lastGameInfo is null) return;
        var p = Path.Combine(_lastGameInfo.TargetDir, "Mods");
        try { Directory.CreateDirectory(p); } catch { }
        OpenInExplorer(p);
    }
    private void OpenConfig_Click(object sender, RoutedEventArgs e) { if (!string.IsNullOrEmpty(_lastGameInfo?.ConfigPath)) OpenInExplorer(_lastGameInfo.ConfigPath); }
    private void OpenReShadeSite_Click(object sender, RoutedEventArgs e) => OpenInExplorer("https://reshade.me/");
    private void OpenAppRoot_Click(object sender, RoutedEventArgs e) => OpenInExplorer(_installRoot);

    private void LoadLocalState()
    {
        _settings = _store.LoadSettings();
        _gamesHistory = _store.LoadGamesHistory();
        MirrorBox.Text = _settings.MirrorPrefix;
        ThemeBox.SelectedIndex = _settings.Theme switch { "Light" => 1, "Dark" => 2, _ => 0 };
        UpdateChannelBox.SelectedIndex = string.Equals(_settings.UpdateChannel, "Beta", StringComparison.OrdinalIgnoreCase) ? 1 : 0;
    }

    private void ThemeBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_isInitializing) return;
        _settings.Theme = ThemeBox.SelectedIndex switch { 1 => "Light", 2 => "Dark", _ => "System" };
        ApplyThemeFromSettings();
        _store.SaveSettings(_settings);
    }

    private void ApplyThemeFromSettings()
    {
        RootGrid.RequestedTheme = _settings.Theme switch { "Light" => ElementTheme.Light, "Dark" => ElementTheme.Dark, _ => ElementTheme.Default };
        SyncTitleBarColors();
    }

    private async void UpdateChannelBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_isInitializing) return;
        _settings.UpdateChannel = UpdateChannelBox.SelectedIndex == 1 ? "Beta" : "Stable";
        _store.SaveSettings(_settings);
        _pendingAppUpdate = null;
        AppUpdateBar.IsOpen = false;
        var label = _settings.UpdateChannel == "Beta" ? "测试版 (Beta)" : "正式版 (Stable)";
        AppUpdateStatusText.Text = $"已切换至「{label}」通道，正在按该通道重新检查更新...";
        await CheckAppUpdateAsync(silentIfLatest: false);
    }

    private void MirrorBox_TextChanged(object sender, TextChangedEventArgs e)
    {
        if (_isInitializing) return;
        _settings.MirrorPrefix = MirrorBox.Text?.Trim() ?? "";
        _store.SaveSettings(_settings);
    }

    private void ApplyResolvedStoragePaths(bool autoMigrateLegacy)
    {
        _storagePaths = StoragePathService.ResolvePaths(_installRoot, autoMigrateLegacy);
        _dataDir = _storagePaths.DataDir;
        _cacheDir = _storagePaths.CacheDir;
        _store = new LocalStoreService(_dataDir);
        UpdateStorageSettingsUi();
    }

    private void UpdateStorageSettingsUi()
    {
        if (DataDirPathText is null || CacheDirPathText is null) return;
        bool hasCustomData = !string.IsNullOrWhiteSpace(_storagePaths.CustomDataDir);
        bool hasCustomCache = !string.IsNullOrWhiteSpace(_storagePaths.CustomCacheDir);
        var defaultTag = _storagePaths.IsPortable ? "便携默认" : "标准默认";

        if (DataDirModeBadge is not null) DataDirModeBadge.Text = hasCustomData ? "自定义目录" : defaultTag;
        if (CacheDirModeBadge is not null) CacheDirModeBadge.Text = hasCustomCache ? "自定义目录" : defaultTag;
        DataDirPathText.Text = _dataDir;
        CacheDirPathText.Text = _cacheDir;
        if (ResetDataDirBtn is not null) ResetDataDirBtn.IsEnabled = hasCustomData;
        if (ResetCacheDirBtn is not null) ResetCacheDirBtn.IsEnabled = hasCustomCache;

        if (CachePageSubtitleText is not null)
        {
            CachePageSubtitleText.Text = $"配置目录：{_dataDir}  ·  缓存目录：{_cacheDir}（可在「设置与关于」中分别自定义并迁移）";
        }
    }

    private async void ChangeDataDir_Click(object sender, RoutedEventArgs e)
    {
        var picker = new FolderPicker { SuggestedStartLocation = PickerLocationId.ComputerFolder };
        picker.FileTypeFilter.Add("*");
        InitializeWithWindow.Initialize(picker, WindowNative.GetWindowHandle(this));
        var folder = await picker.PickSingleFolderAsync();
        if (folder is null) return;
        await PromptAndMigrateSingleDirAsync(isCacheDir: false, newCustomPath: folder.Path);
    }

    private async void ResetDataDir_Click(object sender, RoutedEventArgs e)
    {
        await PromptAndMigrateSingleDirAsync(isCacheDir: false, newCustomPath: null);
    }

    private void OpenDataDir_Click(object sender, RoutedEventArgs e) => OpenInExplorer(_dataDir);

    private async void ChangeCacheDir_Click(object sender, RoutedEventArgs e)
    {
        var picker = new FolderPicker { SuggestedStartLocation = PickerLocationId.ComputerFolder };
        picker.FileTypeFilter.Add("*");
        InitializeWithWindow.Initialize(picker, WindowNative.GetWindowHandle(this));
        var folder = await picker.PickSingleFolderAsync();
        if (folder is null) return;
        await PromptAndMigrateSingleDirAsync(isCacheDir: true, newCustomPath: folder.Path);
    }

    private async void ResetCacheDir_Click(object sender, RoutedEventArgs e)
    {
        await PromptAndMigrateSingleDirAsync(isCacheDir: true, newCustomPath: null);
    }

    private void OpenCacheDirRoot_Click(object sender, RoutedEventArgs e) => OpenInExplorer(_cacheDir);

    private async Task PromptAndMigrateSingleDirAsync(bool isCacheDir, string? newCustomPath)
    {
        bool isReset = string.IsNullOrWhiteSpace(newCustomPath);
        string kindName = isCacheDir ? "缓存目录" : "配置目录";
        var (defData, defCache) = StoragePathService.GetDefaultPaths(_installRoot, _storagePaths.IsPortable);
        string targetPath = isReset ? (isCacheDir ? defCache : defData) : newCustomPath!.Trim();

        var preserveCheck = new CheckBox
        {
            Content = "迁入保留：目标目录已有文件时直接保留（仅补齐缺失文件）",
            IsChecked = true
        };
        var keepSrcCheck = new CheckBox
        {
            Content = "保留原目录中的旧文件（取消勾选则迁移后自动清理原目录文件）",
            IsChecked = !isReset
        };

        var panel = new StackPanel { Spacing = 10 };
        panel.Children.Add(new TextBlock
        {
            Text = $"即将把「{kindName}」切换至：\n{targetPath}",
            TextWrapping = TextWrapping.Wrap,
            FontSize = 13
        });
        panel.Children.Add(preserveCheck);
        panel.Children.Add(keepSrcCheck);

        var dlg = new ContentDialog
        {
            Title = isReset ? $"恢复默认{kindName}并迁移" : $"更改{kindName}并迁移",
            Content = panel,
            PrimaryButtonText = "立即迁移并生效",
            CloseButtonText = "取消",
            DefaultButton = ContentDialogButton.Primary,
            XamlRoot = this.Content.XamlRoot
        };
        if (await dlg.ShowAsync() != ContentDialogResult.Primary) return;

        string oldDir = isCacheDir ? _cacheDir : _dataDir;
        bool preserveExisting = preserveCheck.IsChecked == true;
        bool keepSource = keepSrcCheck.IsChecked == true;

        try
        {
            if (!isCacheDir)
            {
                _store.SaveSettings(_settings);
                _store.SaveGamesHistory(_gamesHistory);
            }

            string? nextCustomData = isCacheDir ? _storagePaths.CustomDataDir : (isReset ? null : targetPath);
            string? nextCustomCache = isCacheDir ? (isReset ? null : targetPath) : _storagePaths.CustomCacheDir;

            StoragePathService.SavePointer(_storagePaths.PointerPath, nextCustomData, nextCustomCache);
            var nextPaths = StoragePathService.ResolvePaths(_installRoot, autoMigrateLegacy: false);
            string newDir = isCacheDir ? nextPaths.CacheDir : nextPaths.DataDir;

            await Task.Run(() => StoragePathService.MigrateDirectory(
                oldDir, newDir, preserveExisting, keepSource,
                skipFileName: isCacheDir ? null : "storage.json"));

            ApplyResolvedStoragePaths(autoMigrateLegacy: false);
            if (!isCacheDir)
            {
                _isInitializing = true;
                LoadLocalState();
                _isInitializing = false;
                ApplyThemeFromSettings();
                RenderGamesHistory();
            }
            await RefreshCacheInfoAsync();

            AppendLog($"{kindName}已切换并迁移至：{newDir}");
            SetUserStatus("success", $"{kindName}迁移完成", "已免重启立即生效", $"✓ 新{kindName}：{newDir}");
        }
        catch (Exception ex)
        {
            ApplyResolvedStoragePaths(autoMigrateLegacy: false);
            AppendLog($"迁移{kindName}失败: {ex.Message}");
            var errDlg = new ContentDialog
            {
                Title = $"{kindName}迁移异常",
                Content = $"目录指针已更新，但部分文件迁移时发生异常：\n{ex.Message}",
                CloseButtonText = "知道了",
                XamlRoot = this.Content.XamlRoot
            };
            await errDlg.ShowAsync();
        }
    }

    private void MirrorPresetDirect_Click(object sender, RoutedEventArgs e) => MirrorBox.Text = "";
    private void MirrorPresetGhfast_Click(object sender, RoutedEventArgs e) => MirrorBox.Text = "https://ghfast.top/";
    private void MirrorPresetGhproxy_Click(object sender, RoutedEventArgs e) => MirrorBox.Text = "https://gh-proxy.com/";

    private async void CheckAppUpdate_Click(object sender, RoutedEventArgs e) => await CheckAppUpdateAsync(silentIfLatest: false);

    private async Task CheckAppUpdateAsync(bool silentIfLatest)
    {
        bool isStandalone = File.Exists(Path.Combine(AppContext.BaseDirectory, "coreclr.dll"));
        var channel = _settings.UpdateChannel;
        var res = await Task.Run(() => NativeCore.CheckAppUpdate(RepoOwner, RepoName, CurrentVersion, channel, isStandalone));
        if (!res.Ok || res.Data is null)
        {
            if (!silentIfLatest) AppUpdateStatusText.Text = $"检查更新失败：{res.Error}";
            return;
        }
        var d = res.Data;
        var chLabel = channel.Equals("Beta", StringComparison.OrdinalIgnoreCase) ? "测试版 (Beta)" : "正式版 (Stable)";
        if (d.HasUpdate)
        {
            _pendingAppUpdate = d;
            var tagKind = d.IsPrerelease ? "测试版" : "正式版";
            AppUpdateBar.Title = $"发现 MigotoStudio 新{tagKind} {d.LatestVersion}";
            AppUpdateBar.Message = $"当前 v{CurrentVersion} → 最新 {d.LatestVersion}（{chLabel} 通道）";
            AppUpdateBar.IsOpen = true;
            AppUpdateStatusText.Text = $"[{chLabel}] 发现新版本 {d.LatestVersion}，可点击顶部横幅立即更新。";
        }
        else
        {
            _pendingAppUpdate = null;
            AppUpdateBar.IsOpen = false;
            if (!silentIfLatest)
            {
                if (!string.IsNullOrWhiteSpace(d.ReleaseNotes) && d.ReleaseNotes.Contains("暂无"))
                {
                    AppUpdateStatusText.Text = d.ReleaseNotes;
                }
                else if (channel.Equals("Beta", StringComparison.OrdinalIgnoreCase) && !d.IsPrerelease && !string.IsNullOrWhiteSpace(d.LatestVersion))
                {
                    AppUpdateStatusText.Text = $"[{chLabel}] 当前暂无更新的 Beta 预发布，远端最新正式版为 {d.LatestVersion}。";
                }
                else
                {
                    AppUpdateStatusText.Text = $"[{chLabel}] 当前已是最新版本 v{CurrentVersion}。";
                }
            }
        }
    }

    private async void ApplyAppUpdate_Click(object sender, RoutedEventArgs e) => await ApplyUpdateAsync(MirrorBox.Text?.Trim() ?? "");
    private async void ApplyAppUpdateMirror_Click(object sender, RoutedEventArgs e) => await ApplyUpdateAsync("https://ghfast.top/");
    private void OpenReleasePage_Click(object sender, RoutedEventArgs e) { if (!string.IsNullOrEmpty(_pendingAppUpdate?.ReleaseUrl)) OpenInExplorer(_pendingAppUpdate.ReleaseUrl); }

    private async Task ApplyUpdateAsync(string mirror)
    {
        if (_pendingAppUpdate?.DownloadUrl is null) return;
        var tempRoot = Path.Combine(_cacheDir, "update_temp");
        Directory.CreateDirectory(tempRoot);
        SetBusy(true, "正在下载 MigotoStudio 更新包...");
        try
        {
            var res = await Task.Run(() => NativeCore.DownloadAppUpdate(_pendingAppUpdate.DownloadUrl, tempRoot, _pendingAppUpdate.AssetName ?? "update.zip", mirror));
            if (res.Ok && !string.IsNullOrEmpty(res.Data))
            {
                SelfUpdateService.LaunchSelfUpdateScript(_installRoot, _cacheDir, tempRoot, res.Data);
                Application.Current.Exit();
            }
            else
            {
                AppendLog($"更新下载失败: {res.Error}");
            }
        }
        finally { SetBusy(false); }
    }

    private void OnNativeProgressChanged(string stage, ulong downloaded, ulong total, ulong speedBps)
    {
        this.DispatcherQueue.TryEnqueue(() =>
        {
            if (!_isBusy) return;
            TaskProgressBanner.Visibility = Visibility.Visible;
            TaskStageText.Text = stage;
            if (total > 0)
            {
                TaskProgressBar.IsIndeterminate = false;
                TaskProgressBar.Value = Math.Min(100.0, downloaded * 100.0 / total);
                var sp = speedBps > 0 ? $" · {FormatBytes(speedBps)}/s" : "";
                TaskStatsText.Text = $"{FormatBytes(downloaded)} / {FormatBytes(total)}{sp}";
            }
            else
            {
                TaskProgressBar.IsIndeterminate = true;
                TaskStatsText.Text = downloaded > 0 ? $"已下载 {FormatBytes(downloaded)}" : "正在连接服务器...";
            }
        });
    }

    private void CancelTask_Click(object sender, RoutedEventArgs e) => NativeCore.CancelCurrentOperation();

    private void SetUserStatus(string tone, string title, string subtitle, params string[] steps)
    {
        UserStatusTitle.Text = title;
        UserStatusSubtitle.Text = subtitle;
        (UserStatusBadge.Background, UserStatusIcon.Foreground, UserStatusIcon.Glyph) = tone switch
        {
            "success" => (new SolidColorBrush(Color.FromArgb(36, 16, 185, 129)), new SolidColorBrush(Color.FromArgb(255, 52, 211, 153)), "\uE73E"),
            "error" => (new SolidColorBrush(Color.FromArgb(40, 239, 68, 68)), new SolidColorBrush(Color.FromArgb(255, 248, 113, 113)), "\uEA39"),
            _ => (new SolidColorBrush(Color.FromArgb(36, 59, 130, 246)), new SolidColorBrush(Color.FromArgb(255, 96, 165, 250)), "\uE946")
        };
        UserStatusStepsPanel.Children.Clear();
        foreach (var raw in steps)
        {
            if (string.IsNullOrWhiteSpace(raw)) continue;
            var t = raw.Trim();
            string glyph = "\uE946";
            Color col = Color.FromArgb(255, 148, 163, 184);
            string text = t;
            if (t.StartsWith("✓")) { glyph = "\uE930"; col = Color.FromArgb(255, 52, 211, 153); text = t[1..].TrimStart(); }
            else if (t.StartsWith("✕")) { glyph = "\uEA39"; col = Color.FromArgb(255, 248, 113, 113); text = t[1..].TrimStart(); }
            else if (t.StartsWith("→")) { glyph = "\uE72A"; col = Color.FromArgb(255, 96, 165, 250); text = t[1..].TrimStart(); }

            var g = new Grid { ColumnSpacing = 8 };
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            g.Children.Add(new FontIcon { FontFamily = (FontFamily)Application.Current.Resources["SymbolThemeFontFamily"], Glyph = glyph, FontSize = 13, Foreground = new SolidColorBrush(col), Margin = new Thickness(0, 2, 0, 0) });
            var tb = new TextBlock { Text = text, FontSize = 12, Opacity = 0.88, TextWrapping = TextWrapping.Wrap };
            Grid.SetColumn(tb, 1);
            g.Children.Add(tb);
            UserStatusStepsPanel.Children.Add(g);
        }
    }

    private void CopyLog_Click(object sender, RoutedEventArgs e)
    {
        var pkg = new DataPackage();
        pkg.SetText(LogBox.Text ?? "");
        Clipboard.SetContent(pkg);
    }

    private void ClearLog_Click(object sender, RoutedEventArgs e) => LogBox.Text = "";
    private void AppendLog(string msg) => LogBox.Text = string.IsNullOrEmpty(LogBox.Text) ? $"[{DateTime.Now:HH:mm:ss}] {msg}" : $"{LogBox.Text}\n[{DateTime.Now:HH:mm:ss}] {msg}";

    private void SetBusy(bool busy, string? stage = null)
    {
        _isBusy = busy;
        TaskProgressBanner.Visibility = busy ? Visibility.Visible : Visibility.Collapsed;
        if (busy && stage is not null) TaskStageText.Text = stage;
        DeployBtn.IsEnabled = !busy;
        SaveConfigOnlyBtn.IsEnabled = !busy;
        UninstallBtn.IsEnabled = !busy;
        DetectBtn.IsEnabled = !busy;
    }

    private static void OpenInExplorer(string path)
    {
        try { Process.Start(new ProcessStartInfo { FileName = path, UseShellExecute = true }); } catch { }
    }

    private static string FormatBytes(ulong b) => b < 1024 ? $"{b} B" : b < 1048576 ? $"{b / 1024.0:F1} KB" : $"{b / 1048576.0:F2} MB";
}
