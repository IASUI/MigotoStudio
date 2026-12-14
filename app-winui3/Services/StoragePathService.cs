using System;
using System.IO;
using System.Text.Json;

namespace MigotoStudio;

internal sealed class StoragePointerConfig
{
    public string? DataDir { get; set; }
    public string? CacheDir { get; set; }
    // Backward compatibility with legacy storage.json
    public string? DataRoot { get; set; }
}

internal sealed record ResolvedStoragePaths(
    bool IsPortable,
    string? CustomDataDir,
    string? CustomCacheDir,
    string PointerPath,
    string DataDir,
    string CacheDir
);

internal static class StoragePathService
{
    private const string AppFolderName = "MigotoStudio";
    private static readonly JsonSerializerOptions JsonOpts = new() { WriteIndented = true };

    public static bool IsPortableMode(string installRoot)
    {
        bool hasUninstaller = File.Exists(Path.Combine(installRoot, "unins000.exe"));
        if (hasUninstaller)
        {
            var strayPortable = Path.Combine(installRoot, ".portable");
            if (File.Exists(strayPortable))
            {
                try { File.Delete(strayPortable); } catch { }
            }
            return false;
        }

        if (File.Exists(Path.Combine(installRoot, ".portable")))
            return true;

        return Directory.Exists(Path.Combine(installRoot, "data"));
    }

    public static string GetPointerFilePath(string installRoot, bool isPortable)
    {
        if (isPortable)
            return Path.Combine(installRoot, "storage.json");

        var roaming = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),
            AppFolderName);
        return Path.Combine(roaming, "storage.json");
    }

    public static StoragePointerConfig LoadPointer(string pointerPath)
    {
        try
        {
            if (File.Exists(pointerPath))
            {
                var json = File.ReadAllText(pointerPath);
                return JsonSerializer.Deserialize<StoragePointerConfig>(json) ?? new StoragePointerConfig();
            }
        }
        catch { }
        return new StoragePointerConfig();
    }

    public static void SavePointer(string pointerPath, string? customDataDir, string? customCacheDir)
    {
        var dir = Path.GetDirectoryName(pointerPath);
        if (!string.IsNullOrEmpty(dir))
            Directory.CreateDirectory(dir);

        var cfg = new StoragePointerConfig
        {
            DataDir = string.IsNullOrWhiteSpace(customDataDir) ? null : customDataDir.Trim(),
            CacheDir = string.IsNullOrWhiteSpace(customCacheDir) ? null : customCacheDir.Trim(),
            DataRoot = null
        };
        File.WriteAllText(pointerPath, JsonSerializer.Serialize(cfg, JsonOpts));
    }

    public static (string DefaultDataDir, string DefaultCacheDir) GetDefaultPaths(string installRoot, bool isPortable)
    {
        if (isPortable)
        {
            return (Path.Combine(installRoot, "data"), Path.Combine(installRoot, "cache"));
        }
        var dataDir = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),
            AppFolderName);
        var cacheDir = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
            AppFolderName,
            "Cache");
        return (dataDir, cacheDir);
    }

    public static ResolvedStoragePaths ResolvePaths(string installRoot, bool autoMigrateLegacy = true)
    {
        bool isPortable = IsPortableMode(installRoot);
        string pointerPath = GetPointerFilePath(installRoot, isPortable);
        var ptr = LoadPointer(pointerPath);

        string? customData = string.IsNullOrWhiteSpace(ptr.DataDir) ? null : ptr.DataDir.Trim();
        string? customCache = string.IsNullOrWhiteSpace(ptr.CacheDir) ? null : ptr.CacheDir.Trim();

        // Backward compatibility: expand legacy DataRoot if separate fields are empty
        if (customData is null && customCache is null && !string.IsNullOrWhiteSpace(ptr.DataRoot))
        {
            var trimmed = ptr.DataRoot.Trim().TrimEnd('\\', '/');
            if (string.Equals(Path.GetFileName(trimmed), "data", StringComparison.OrdinalIgnoreCase))
            {
                customData = trimmed;
                var parent = Directory.GetParent(trimmed)?.FullName ?? trimmed;
                customCache = Path.Combine(parent, "cache");
            }
            else
            {
                customData = Path.Combine(trimmed, "data");
                customCache = Path.Combine(trimmed, "cache");
            }
        }

        var (defData, defCache) = GetDefaultPaths(installRoot, isPortable);
        string dataDir = customData ?? defData;
        string cacheDir = customCache ?? defCache;

        if (!isPortable && autoMigrateLegacy)
        {
            if (customData is null)
            {
                var legacyData = Path.Combine(installRoot, "data");
                if (Directory.Exists(legacyData))
                    CopyDirectoryFiles(legacyData, dataDir, preserveTargetExisting: true, skipFileName: "storage.json");
            }
            if (customCache is null)
            {
                var legacyCache = Path.Combine(installRoot, "cache");
                if (Directory.Exists(legacyCache))
                    CopyDirectoryFiles(legacyCache, cacheDir, preserveTargetExisting: true);
            }
        }

        Directory.CreateDirectory(dataDir);
        Directory.CreateDirectory(cacheDir);
        return new ResolvedStoragePaths(isPortable, customData, customCache, pointerPath, dataDir, cacheDir);
    }

    public static void MigrateDirectory(
        string oldDir,
        string newDir,
        bool preserveTargetExisting,
        bool keepSourceFiles,
        string? skipFileName = null)
    {
        if (PathsEqual(oldDir, newDir) || !Directory.Exists(oldDir))
            return;

        string fullOld = Path.GetFullPath(oldDir).TrimEnd('\\', '/');
        string fullNew = Path.GetFullPath(newDir).TrimEnd('\\', '/');
        CopyDirectoryFiles(fullOld, fullNew, preserveTargetExisting, skipFileName, fullNew);
        if (!keepSourceFiles)
            CleanDirectoryExcept(fullOld, skipFileName, fullNew);
    }

    private static bool PathsEqual(string a, string b)
    {
        return string.Equals(
            Path.GetFullPath(a).TrimEnd('\\', '/'),
            Path.GetFullPath(b).TrimEnd('\\', '/'),
            StringComparison.OrdinalIgnoreCase);
    }

    private static void CopyDirectoryFiles(
        string srcDir,
        string dstDir,
        bool preserveTargetExisting,
        string? skipFileName = null,
        string? excludeSubtree = null)
    {
        Directory.CreateDirectory(dstDir);
        foreach (var file in Directory.GetFiles(srcDir))
        {
            var name = Path.GetFileName(file);
            if (skipFileName is not null && name.Equals(skipFileName, StringComparison.OrdinalIgnoreCase))
                continue;
            var dstFile = Path.Combine(dstDir, name);
            if (preserveTargetExisting && File.Exists(dstFile))
                continue;
            try
            {
                File.Copy(file, dstFile, overwrite: !preserveTargetExisting);
            }
            catch { }
        }
        foreach (var sub in Directory.GetDirectories(srcDir))
        {
            if (excludeSubtree is not null && PathsEqual(sub, excludeSubtree))
                continue;
            var name = Path.GetFileName(sub);
            CopyDirectoryFiles(sub, Path.Combine(dstDir, name), preserveTargetExisting, null, excludeSubtree);
        }
    }

    private static void CleanDirectoryExcept(string dir, string? skipFileName = null, string? excludeSubtree = null)
    {
        try
        {
            foreach (var file in Directory.GetFiles(dir))
            {
                var name = Path.GetFileName(file);
                if (skipFileName is not null && name.Equals(skipFileName, StringComparison.OrdinalIgnoreCase))
                    continue;
                try { File.Delete(file); } catch { }
            }
            foreach (var sub in Directory.GetDirectories(dir))
            {
                if (excludeSubtree is not null && PathsEqual(sub, excludeSubtree))
                    continue;
                try { Directory.Delete(sub, recursive: true); } catch { }
            }
        }
        catch { }
    }
}
