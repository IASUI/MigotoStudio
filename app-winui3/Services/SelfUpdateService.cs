using Microsoft.Win32;
using System;
using System.Diagnostics;
using System.IO;
using System.Text;

namespace MigotoStudio;

internal static class SelfUpdateService
{
    private const string UninstallRegSubKey = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\{8E9B3F21-4C5A-4D7E-9A12-3D11F0A8B6C1}_is1";

    public static void SyncInstalledAppRegistryVersion(string currentVersion)
    {
        try
        {
            using var key = Registry.CurrentUser.OpenSubKey(UninstallRegSubKey, writable: true);
            if (key is null) return;
            key.SetValue("DisplayName", "MigotoStudio", RegistryValueKind.String);
            key.SetValue("DisplayVersion", currentVersion, RegistryValueKind.String);
        }
        catch { }
    }

    public static void CleanupResidualUpdateTemp(string cacheDir)
    {
        try
        {
            var tempRoot = Path.Combine(cacheDir, "update_temp");
            if (Directory.Exists(tempRoot))
            {
                Directory.Delete(tempRoot, recursive: true);
            }
        }
        catch { }
    }

    public static void LaunchSelfUpdateScript(string installRoot, string cacheDir, string updateTempRoot, string zipPath)
    {
        Directory.CreateDirectory(updateTempRoot);
        var scriptPath = Path.Combine(updateTempRoot, "apply-update.ps1");
        var logPath = Path.Combine(cacheDir, "update.log");
        var currentPid = Environment.ProcessId;

        var ps = new StringBuilder();
        ps.AppendLine("$ErrorActionPreference = 'Stop'");
        ps.AppendLine($"$tempRoot = '{updateTempRoot.Replace("'", "''")}'");
        ps.AppendLine($"$installRoot = '{installRoot.Replace("'", "''")}'");
        ps.AppendLine($"$zipPath = '{zipPath.Replace("'", "''")}'");
        ps.AppendLine($"$logPath = '{logPath.Replace("'", "''")}'");
        ps.AppendLine("Set-Location -LiteralPath $tempRoot");
        ps.AppendLine($"for ($i = 0; $i -lt 40; $i++) {{ if (-not (Get-Process -Id {currentPid} -ErrorAction SilentlyContinue)) {{ break }}; Start-Sleep -Milliseconds 250 }}");
        ps.AppendLine("Start-Sleep -Milliseconds 400");
        ps.AppendLine("try {");
        ps.AppendLine("  $extractDir = Join-Path $tempRoot 'extracted'");
        ps.AppendLine("  if (Test-Path $extractDir) { Remove-Item -Recurse -Force $extractDir }");
        ps.AppendLine("  Expand-Archive -LiteralPath $zipPath -DestinationPath $extractDir -Force");
        ps.AppendLine("  $srcRoot = $extractDir");
        ps.AppendLine("  $sub = Get-ChildItem -LiteralPath $extractDir -Directory");
        ps.AppendLine("  if ($sub.Count -eq 1 -and (Test-Path (Join-Path $sub[0].FullName 'app'))) { $srcRoot = $sub[0].FullName }");
        ps.AppendLine("  $pkgPortable = Join-Path $srcRoot '.portable'");
        ps.AppendLine("  if (Test-Path $pkgPortable) { Remove-Item -Force $pkgPortable -ErrorAction SilentlyContinue }");
        ps.AppendLine("  foreach ($subName in @('app', 'native')) {");
        ps.AppendLine("    $dst = Join-Path $installRoot $subName");
        ps.AppendLine("    $src = Join-Path $srcRoot $subName");
        ps.AppendLine("    if (Test-Path $src) {");
        ps.AppendLine("      if (Test-Path $dst) { try { Remove-Item -Recurse -Force $dst } catch { Get-ChildItem -LiteralPath $dst -Force | Remove-Item -Recurse -Force -ErrorAction SilentlyContinue } }");
        ps.AppendLine("      Copy-Item -Recurse -Force $src $dst");
        ps.AppendLine("    }");
        ps.AppendLine("  }");
        ps.AppendLine("  $launcherSrc = Join-Path $srcRoot 'MigotoStudio.exe'");
        ps.AppendLine("  if (Test-Path $launcherSrc) { Copy-Item -Force $launcherSrc (Join-Path $installRoot 'MigotoStudio.exe') }");
        ps.AppendLine("  $exe = Join-Path $installRoot 'MigotoStudio.exe'");
        ps.AppendLine("  if (-not (Test-Path $exe)) { $exe = Join-Path $installRoot 'app\\MigotoStudio.App.exe' }");
        ps.AppendLine("  Start-Process -FilePath $exe -WorkingDirectory $installRoot");
        ps.AppendLine("} catch {");
        ps.AppendLine("  $_ | Out-File -FilePath $logPath -Encoding UTF8");
        ps.AppendLine("}");

        File.WriteAllText(scriptPath, ps.ToString(), new UTF8Encoding(true));

        Process.Start(new ProcessStartInfo
        {
            FileName = "powershell.exe",
            Arguments = $"-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File \"{scriptPath}\"",
            WorkingDirectory = updateTempRoot,
            UseShellExecute = false,
            CreateNoWindow = true
        });
    }
}
