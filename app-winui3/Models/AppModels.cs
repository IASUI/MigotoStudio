namespace MigotoStudio;

internal sealed class UserSettings
{
    public string Theme { get; set; } = "System"; // "System" | "Light" | "Dark"
    public string UpdateChannel { get; set; } = "Stable"; // "Stable" | "Beta"
    public int WindowWidth { get; set; } = 1140;
    public int WindowHeight { get; set; } = 750;
    public string MirrorPrefix { get; set; } = "";
    public bool EnableOverlay { get; set; } = true;
    public bool HideGreenText { get; set; } = true;
    public bool AutoLoadProfile { get; set; } = true;
    public string ToggleHotkey { get; set; } = "Insert";
    public float GlassOpacity { get; set; } = 0.56f;
    public float GlassBlur { get; set; } = 26.0f;
}

internal sealed class ManagedGameRecord
{
    public string InputDir { get; set; } = "";
    public string TargetDir { get; set; } = "";
    public string DisplayName { get; set; } = "";
    public string ExeName { get; set; } = "";
    public string Engine { get; set; } = "";
    public string GraphicsApi { get; set; } = "";
    public string Arch { get; set; } = "";
    public string Backend { get; set; } = "";
    public bool Deployed { get; set; }
    public string LastUpdated { get; set; } = "";
}
