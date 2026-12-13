using System;
using System.IO;
using System.Text.Json;

namespace MigotoStudio;

internal sealed class StoragePointerConfig
{
    public string? DataRoot { get; set; }
}

internal sealed record ResolvedStoragePaths(
    bool IsPortable,
    string? CustomDataRoot,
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
        if (File.Exists(Path.Combine(installRoot, ".portable")))
            return true;

        bool hasUninstaller = File.Exists(Path.Combine(installRoot, "unins000.exe"));
        bool hasLegacyData = Directory.Exists(Path.Combine(installRoot, "data"));
        return !hasUninstaller && hasLegacyData;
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

    public static string? LoadCustomDataRoot(string pointerPath)
    {
        try
        {
            if (File.Exists(pointerPath))
            {
                var json = File.ReadAllText(pointerPath);
                var cfg = JsonSerializer.Deserialize<StoragePointerConfig>(json);
                var root = cfg?.DataRoot?.Trim();
                if (!string.IsNullOrWhiteSpace(root))
                    return root;
            }
        }
        catch { }
        return null;
    }

    public static void SaveCustomDataRoot(string pointerPath, string? dataRoot)
    {
        var dir = Path.GetDirectoryName(pointerPath);
        if (!string.IsNullOrEmpty(dir))
            Directory.CreateDirectory(dir);

        var cfg = new StoragePointerConfig
        {
            DataRoot = string.IsNullOrWhiteSpace(dataRoot) ? null : dataRoot.Trim()
        };
        File.WriteAllText(pointerPath, JsonSerializer.Serialize(cfg, JsonOpts));
    }

    public static ResolvedStoragePaths ResolvePaths(string installRoot, bool autoMigrateLegacy = true)
    {
        bool isPortable = IsPortableMode(installRoot);
        string pointerPath = GetPointerFilePath(installRoot, isPortable);
        string? customRoot = LoadCustomDataRoot(pointerPath);

        string dataDir;
        string cacheDir;

        if (!string.IsNullOrWhiteSpace(customRoot))
        {
            dataDir = Path.Combine(customRoot, "data");
            cacheDir = Path.Combine(customRoot, "cache");
        }
        else if (isPortable)
        {
            dataDir = Path.Combine(installRoot, "data");
            cacheDir = Path.Combine(installRoot, "cache");
        }
        else
        {
            dataDir = Path.Combine(
                Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),
                AppFolderName);
            cacheDir = Path.Combine(
                Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                AppFolderName,
                "Cache");

            if (autoMigrateLegacy)
            {
                var legacyData = Path.Combine(installRoot, "data");
                var legacyCache = Path.Combine(installRoot, "cache");
                if (Directory.Exists(legacyData))
                    CopyDirectoryFiles(legacyData, dataDir, preserveTargetExisting: true);
                if (Directory.Exists(legacyCache))
                    CopyDirectoryFiles(legacyCache, cacheDir, preserveTargetExisting: true);
            }
        }

        Directory.CreateDirectory(dataDir);
        Directory.CreateDirectory(cacheDir);
        return new ResolvedStoragePaths(isPortable, customRoot, pointerPath, dataDir, cacheDir);
    }

    public static void MigrateStorage(
        string oldDataDir,
        string oldCacheDir,
        string newDataDir,
        string newCacheDir,
        bool preserveTargetExisting,
        bool keepSourceFiles)
    {
        if (!PathsEqual(oldDataDir, newDataDir) && Directory.Exists(oldDataDir))
        {
            CopyDirectoryFiles(oldDataDir, newDataDir, preserveTargetExisting, skipFileName: "storage.json");
            if (!keepSourceFiles)
                CleanDirectoryExcept(oldDataDir, skipFileName: "storage.json");
        }

        if (!PathsEqual(oldCacheDir, newCacheDir) && Directory.Exists(oldCacheDir))
        {
            CopyDirectoryFiles(oldCacheDir, newCacheDir, preserveTargetExisting);
            if (!keepSourceFiles)
                CleanDirectoryExcept(oldCacheDir);
        }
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
        string? skipFileName = null)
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
            File.Copy(file, dstFile, overwrite: !preserveTargetExisting);
        }
        foreach (var sub in Directory.GetDirectories(srcDir))
        {
            var name = Path.GetFileName(sub);
            CopyDirectoryFiles(sub, Path.Combine(dstDir, name), preserveTargetExisting);
        }
    }

    private static void CleanDirectoryExcept(string dir, string? skipFileName = null)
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
                try { Directory.Delete(sub, recursive: true); } catch { }
            }
        }
        catch { }
    }
}
