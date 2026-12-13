using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace MigotoStudio;

public sealed record ApiEnvelope<T>(
    [property: JsonPropertyName("ok")] bool Ok,
    [property: JsonPropertyName("data")] T? Data,
    [property: JsonPropertyName("error")] string? Error
);

public sealed record GameInfoDto(
    [property: JsonPropertyName("input_dir")] string InputDir,
    [property: JsonPropertyName("target_dir")] string TargetDir,
    [property: JsonPropertyName("exe_name")] string? ExeName,
    [property: JsonPropertyName("engine")] string Engine,
    [property: JsonPropertyName("arch")] string Arch,
    [property: JsonPropertyName("graphics_api")] string GraphicsApi,
    [property: JsonPropertyName("has_3dmigoto")] bool Has3DMigoto,
    [property: JsonPropertyName("has_overlay")] bool HasOverlay,
    [property: JsonPropertyName("has_reshade")] bool HasReShade,
    [property: JsonPropertyName("has_shader_toggler")] bool HasShaderToggler,
    [property: JsonPropertyName("has_d3d11_conflict")] bool HasD3d11Conflict,
    [property: JsonPropertyName("conflict_note")] string? ConflictNote,
    [property: JsonPropertyName("recommended_backend")] string RecommendedBackend,
    [property: JsonPropertyName("recommendation_reason")] string RecommendationReason,
    [property: JsonPropertyName("config_path")] string? ConfigPath,
    [property: JsonPropertyName("mods_dir")] string? ModsDir,
    [property: JsonPropertyName("hidden_rule_count")] int HiddenRuleCount,
    [property: JsonPropertyName("mod_count")] int ModCount
);

public sealed record HiddenRuleDto(
    [property: JsonPropertyName("id")] string Id,
    [property: JsonPropertyName("name")] string Name,
    [property: JsonPropertyName("kind")] string Kind,
    [property: JsonPropertyName("hash")] string Hash,
    [property: JsonPropertyName("enabled")] bool Enabled
);

public sealed record ModEntryDto(
    [property: JsonPropertyName("name")] string Name,
    [property: JsonPropertyName("rel_path")] string RelPath,
    [property: JsonPropertyName("enabled")] bool Enabled
);

public sealed record IniEntryDto(
    [property: JsonPropertyName("section")] string Section,
    [property: JsonPropertyName("key")] string Key,
    [property: JsonPropertyName("value")] string Value
);

public sealed record OverlayProfileDto(
    [property: JsonPropertyName("enabled")] bool Enabled,
    [property: JsonPropertyName("hide_green_text")] bool HideGreenText,
    [property: JsonPropertyName("auto_load_on_start")] bool AutoLoadOnStart,
    [property: JsonPropertyName("toggle_hotkey")] string ToggleHotkey,
    [property: JsonPropertyName("glass_opacity")] float GlassOpacity,
    [property: JsonPropertyName("glass_blur")] float GlassBlur,
    [property: JsonPropertyName("master_rules_enabled")] bool MasterRulesEnabled,
    [property: JsonPropertyName("stereo_enabled")] bool StereoEnabled,
    [property: JsonPropertyName("stereo_mode")] string StereoMode,
    [property: JsonPropertyName("separation")] float Separation,
    [property: JsonPropertyName("convergence")] float Convergence,
    [property: JsonPropertyName("hidden_rules")] List<HiddenRuleDto>? HiddenRules
);

public sealed record DeployRequestDto(
    [property: JsonPropertyName("game_dir")] string GameDir,
    [property: JsonPropertyName("backend_mode")] string BackendMode,
    [property: JsonPropertyName("enable_overlay")] bool EnableOverlay,
    [property: JsonPropertyName("hide_green_text")] bool HideGreenText,
    [property: JsonPropertyName("auto_load_profile")] bool AutoLoadProfile,
    [property: JsonPropertyName("toggle_hotkey")] string ToggleHotkey,
    [property: JsonPropertyName("force_reinstall")] bool ForceReinstall,
    [property: JsonPropertyName("force_dx11_unreal")] bool ForceDx11Unreal,
    [property: JsonPropertyName("mirror_prefix")] string MirrorPrefix,
    [property: JsonPropertyName("cache_dir")] string CacheDir,
    [property: JsonPropertyName("native_dir")] string NativeDir,
    [property: JsonPropertyName("glass_opacity")] float GlassOpacity,
    [property: JsonPropertyName("glass_blur")] float GlassBlur,
    [property: JsonPropertyName("stereo_enabled")] bool StereoEnabled,
    [property: JsonPropertyName("stereo_mode")] string StereoMode,
    [property: JsonPropertyName("separation")] float Separation,
    [property: JsonPropertyName("convergence")] float Convergence,
    [property: JsonPropertyName("hidden_rules")] List<HiddenRuleDto> HiddenRules,
    [property: JsonPropertyName("extra_ini_entries")] List<IniEntryDto> ExtraIniEntries
);

public sealed record GameConfigDto(
    [property: JsonPropertyName("target_dir")] string TargetDir,
    [property: JsonPropertyName("config_path")] string ConfigPath,
    [property: JsonPropertyName("profile")] OverlayProfileDto Profile,
    [property: JsonPropertyName("mods")] List<ModEntryDto> Mods,
    [property: JsonPropertyName("all_ini_entries")] List<IniEntryDto> AllIniEntries
);

public sealed record UninstallRequestDto(
    [property: JsonPropertyName("game_dir")] string GameDir,
    [property: JsonPropertyName("keep_mods_and_rules")] bool KeepModsAndRules
);

public sealed record CacheFileEntryDto(
    [property: JsonPropertyName("name")] string Name,
    [property: JsonPropertyName("size_bytes")] ulong SizeBytes
);

public sealed record CacheInfoDto(
    [property: JsonPropertyName("cache_dir")] string CacheDir,
    [property: JsonPropertyName("file_count")] int FileCount,
    [property: JsonPropertyName("total_bytes")] ulong TotalBytes,
    [property: JsonPropertyName("files")] List<CacheFileEntryDto> Files
);

public sealed record AppUpdateDto(
    [property: JsonPropertyName("current_version")] string CurrentVersion,
    [property: JsonPropertyName("latest_version")] string LatestVersion,
    [property: JsonPropertyName("has_update")] bool HasUpdate,
    [property: JsonPropertyName("release_url")] string ReleaseUrl,
    [property: JsonPropertyName("download_url")] string? DownloadUrl,
    [property: JsonPropertyName("asset_name")] string? AssetName,
    [property: JsonPropertyName("release_notes")] string ReleaseNotes,
    [property: JsonPropertyName("is_prerelease")] bool IsPrerelease
);

internal static class NativeCore
{
    private const string DllName = "migotostudio_core";

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate void NativeProgressDelegate(IntPtr stagePtr, ulong downloaded, ulong total, ulong speedBps);

    private static NativeProgressDelegate? _progressDelegate;
    public static event Action<string, ulong, ulong, ulong>? ProgressChanged;

    static NativeCore()
    {
        NativeLibrary.SetDllImportResolver(typeof(NativeCore).Assembly, (name, _, _) =>
        {
            if (name != DllName) return IntPtr.Zero;
            var baseDir = AppContext.BaseDirectory.TrimEnd('\\', '/');
            var parent = Directory.GetParent(baseDir)?.FullName ?? baseDir;
            foreach (var candidate in new[]
            {
                Path.Combine(parent, "native", "migotostudio_core.dll"),
                Path.Combine(baseDir, "native", "migotostudio_core.dll"),
                Path.Combine(baseDir, "migotostudio_core.dll")
            })
            {
                if (File.Exists(candidate) && NativeLibrary.TryLoad(candidate, out var h))
                    return h;
            }
            return IntPtr.Zero;
        });
    }

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    private static extern void migoto_free_string(IntPtr ptr);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    private static extern void migoto_set_progress_callback(NativeProgressDelegate? cb);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    private static extern void migoto_cancel_operation();

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr migoto_detect_game(byte[] gameDirUtf8);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr migoto_deploy(byte[] reqJsonUtf8);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr migoto_save_config(byte[] reqJsonUtf8);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr migoto_read_game_config(byte[] gameDirUtf8);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr migoto_toggle_mod(byte[] gameDirUtf8, byte[] relPathUtf8, [MarshalAs(UnmanagedType.I1)] bool enable);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr migoto_uninstall(byte[] reqJsonUtf8);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr migoto_list_cache(byte[] cacheDirUtf8);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr migoto_clear_cache(byte[] cacheDirUtf8);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr migoto_check_app_update(byte[] owner, byte[] repo, byte[] currentVer, byte[] channel, [MarshalAs(UnmanagedType.I1)] bool isStandalone);

    [DllImport(DllName, CallingConvention = CallingConvention.Cdecl)]
    private static extern IntPtr migoto_download_app_update(byte[] url, byte[] destDir, byte[] filename, byte[] mirror);

    private static byte[] ToUtf8Z(string s)
    {
        var bytes = Encoding.UTF8.GetBytes(s ?? "");
        var z = new byte[bytes.Length + 1];
        Buffer.BlockCopy(bytes, 0, z, 0, bytes.Length);
        return z;
    }

    private static ApiEnvelope<T> ConsumeJson<T>(IntPtr ptr)
    {
        if (ptr == IntPtr.Zero) return new ApiEnvelope<T>(false, default, "内核返回空指针");
        try
        {
            var json = Marshal.PtrToStringUTF8(ptr) ?? "";
            return JsonSerializer.Deserialize<ApiEnvelope<T>>(json)
                   ?? new ApiEnvelope<T>(false, default, "内核响应解析失败");
        }
        finally
        {
            migoto_free_string(ptr);
        }
    }

    public static void EnableProgressCallback()
    {
        _progressDelegate = (stagePtr, downloaded, total, speed) =>
        {
            var stage = stagePtr == IntPtr.Zero ? "" : (Marshal.PtrToStringUTF8(stagePtr) ?? "");
            ProgressChanged?.Invoke(stage, downloaded, total, speed);
        };
        migoto_set_progress_callback(_progressDelegate);
    }

    public static void CancelCurrentOperation() => migoto_cancel_operation();

    public static ApiEnvelope<GameInfoDto> DetectGame(string dir) => ConsumeJson<GameInfoDto>(migoto_detect_game(ToUtf8Z(dir)));
    public static ApiEnvelope<string> Deploy(DeployRequestDto req) => ConsumeJson<string>(migoto_deploy(ToUtf8Z(JsonSerializer.Serialize(req))));
    public static ApiEnvelope<string> SaveConfigOnly(DeployRequestDto req) => ConsumeJson<string>(migoto_save_config(ToUtf8Z(JsonSerializer.Serialize(req))));
    public static ApiEnvelope<GameConfigDto> ReadGameConfig(string dir) => ConsumeJson<GameConfigDto>(migoto_read_game_config(ToUtf8Z(dir)));
    public static ApiEnvelope<string> ToggleMod(string dir, string relPath, bool enable) => ConsumeJson<string>(migoto_toggle_mod(ToUtf8Z(dir), ToUtf8Z(relPath), enable));
    public static ApiEnvelope<string> Uninstall(UninstallRequestDto req) => ConsumeJson<string>(migoto_uninstall(ToUtf8Z(JsonSerializer.Serialize(req))));
    public static ApiEnvelope<CacheInfoDto> ListCache(string cacheDir) => ConsumeJson<CacheInfoDto>(migoto_list_cache(ToUtf8Z(cacheDir)));
    public static ApiEnvelope<string> ClearCache(string cacheDir) => ConsumeJson<string>(migoto_clear_cache(ToUtf8Z(cacheDir)));
    public static ApiEnvelope<AppUpdateDto> CheckAppUpdate(string owner, string repo, string ver, string channel, bool isStandalone)
        => ConsumeJson<AppUpdateDto>(migoto_check_app_update(ToUtf8Z(owner), ToUtf8Z(repo), ToUtf8Z(ver), ToUtf8Z(channel), isStandalone));
    public static ApiEnvelope<string> DownloadAppUpdate(string url, string destDir, string filename, string mirror)
        => ConsumeJson<string>(migoto_download_app_update(ToUtf8Z(url), ToUtf8Z(destDir), ToUtf8Z(filename), ToUtf8Z(mirror)));
}
