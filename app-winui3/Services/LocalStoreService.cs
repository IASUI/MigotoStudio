using System;
using System.Collections.Generic;
using System.IO;
using System.Text.Json;

namespace MigotoStudio;

internal sealed class LocalStoreService
{
    private static readonly JsonSerializerOptions JsonOpts = new() { WriteIndented = true };
    private readonly string _settingsPath;
    private readonly string _gamesPath;

    public LocalStoreService(string dataDir)
    {
        Directory.CreateDirectory(dataDir);
        _settingsPath = Path.Combine(dataDir, "settings.json");
        _gamesPath = Path.Combine(dataDir, "games.json");
    }

    public UserSettings LoadSettings()
    {
        try
        {
            if (File.Exists(_settingsPath))
            {
                var json = File.ReadAllText(_settingsPath);
                return JsonSerializer.Deserialize<UserSettings>(json) ?? new UserSettings();
            }
        }
        catch { }
        return new UserSettings();
    }

    public void SaveSettings(UserSettings settings)
    {
        try
        {
            File.WriteAllText(_settingsPath, JsonSerializer.Serialize(settings, JsonOpts));
        }
        catch { }
    }

    public List<ManagedGameRecord> LoadGamesHistory()
    {
        try
        {
            if (File.Exists(_gamesPath))
            {
                var json = File.ReadAllText(_gamesPath);
                return JsonSerializer.Deserialize<List<ManagedGameRecord>>(json) ?? [];
            }
        }
        catch { }
        return [];
    }

    public void SaveGamesHistory(List<ManagedGameRecord> games)
    {
        try
        {
            File.WriteAllText(_gamesPath, JsonSerializer.Serialize(games, JsonOpts));
        }
        catch { }
    }
}
