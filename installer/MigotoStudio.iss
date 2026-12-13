#define MyAppName "MigotoStudio"
#ifndef MyAppVersion
  #define MyAppVersion "1.0.0"
#endif
#define MyAppPublisher "IASUI"
#define MyAppURL "https://github.com/IASUI/MigotoStudio"
#define MyAppExeName "MigotoStudio.exe"

[Setup]
AppId={{8E9B3F21-4C5A-4D7E-9A12-3D11F0A8B6C1}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}/issues
AppUpdatesURL={#MyAppURL}/releases
DefaultDirName={localappdata}\Programs\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputDir=..\dist
OutputBaseFilename=MigotoStudio-Setup-win-x64
SetupIconFile=..\app-winui3\Assets\MigotoStudio.ico
UninstallDisplayName={#MyAppName}
UninstallDisplayIcon={app}\{#MyAppExeName}
Compression=lzma2/fast
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
AppMutex=Local\MigotoStudio_App_Mutex_v1
CloseApplications=force
CloseApplicationsFilter=*.exe,*.dll
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "..\dist\portable\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; IconFilename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; IconFilename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[UninstallDelete]
Type: filesandordirs; Name: "{app}\app"
Type: filesandordirs; Name: "{app}\native"
Type: files; Name: "{app}\.portable"

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#MyAppName}}"; Flags: nowait postinstall skipifsilent

[Code]
var
  DownloadPage: TDownloadWizardPage;
  NeedDotNet: Boolean;
  NeedWinAppSdk: Boolean;
  PrevInstallDir: String;

procedure CloseRunningMigotoStudio();
var
  ResultCode: Integer;
begin
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /T /IM MigotoStudio.App.exe', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /T /IM MigotoStudio.exe', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  Sleep(400);
end;

procedure CopyDirFilesIfMissing(const SrcDir, DstDir: String);
var
  FindRec: TFindRec;
  SrcPath, DstPath: String;
begin
  if not DirExists(SrcDir) then Exit;
  ForceDirectories(DstDir);
  if FindFirst(AddBackslash(SrcDir) + '*', FindRec) then
  begin
    try
      repeat
        if (FindRec.Name <> '.') and (FindRec.Name <> '..') then
        begin
          SrcPath := AddBackslash(SrcDir) + FindRec.Name;
          DstPath := AddBackslash(DstDir) + FindRec.Name;
          if (FindRec.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0 then
          begin
            CopyDirFilesIfMissing(SrcPath, DstPath);
          end
          else if not FileExists(DstPath) then
          begin
            FileCopy(SrcPath, DstPath, False);
          end;
        end;
      until not FindNext(FindRec);
    finally
      FindClose(FindRec);
    end;
  end;
end;

procedure MigrateLegacyDataFrom(const SourceRoot: String);
var
  RoamingDir, LocalCacheDir: String;
begin
  if (SourceRoot = '') or (not DirExists(SourceRoot)) then Exit;
  RoamingDir := ExpandConstant('{userappdata}\MigotoStudio');
  LocalCacheDir := ExpandConstant('{localappdata}\MigotoStudio\Cache');
  if DirExists(AddBackslash(SourceRoot) + 'data') then
    CopyDirFilesIfMissing(AddBackslash(SourceRoot) + 'data', RoamingDir);
  if DirExists(AddBackslash(SourceRoot) + 'cache\packages') then
    CopyDirFilesIfMissing(AddBackslash(SourceRoot) + 'cache\packages', AddBackslash(LocalCacheDir) + 'packages');
end;

function InitializeSetup(): Boolean;
var
  UninstallKey: String;
begin
  Result := True;
  PrevInstallDir := '';
  UninstallKey := 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{8E9B3F21-4C5A-4D7E-9A12-3D11F0A8B6C1}_is1';
  if not RegQueryStringValue(HKCU, UninstallKey, 'InstallLocation', PrevInstallDir) then
    RegQueryStringValue(HKLM, UninstallKey, 'InstallLocation', PrevInstallDir);
  PrevInstallDir := RemoveBackslashUnlessRoot(Trim(PrevInstallDir));
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  CloseRunningMigotoStudio();
  Result := '';
end;

function InitializeUninstall(): Boolean;
begin
  CloseRunningMigotoStudio();
  Result := True;
end;

function DirHasPrefix(const BaseDir, Prefix: String): Boolean;
var
  FindRec: TFindRec;
begin
  Result := False;
  if not DirExists(BaseDir) then Exit;
  if FindFirst(AddBackslash(BaseDir) + Prefix + '*', FindRec) then
  begin
    try
      repeat
        if (FindRec.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0 then
        begin
          Result := True;
          Exit;
        end;
      until not FindNext(FindRec);
    finally
      FindClose(FindRec);
    end;
  end;
end;

function RegValuesHavePrefix(RootKey: Integer; const SubKey, Prefix: String): Boolean;
var
  Names: TArrayOfString;
  I: Integer;
begin
  Result := False;
  if RegGetValueNames(RootKey, SubKey, Names) then
  begin
    for I := 0 to GetArrayLength(Names) - 1 do
    begin
      if Pos(Prefix, Names[I]) = 1 then
      begin
        Result := True;
        Exit;
      end;
    end;
  end;
end;

function HasDotNet8Desktop(): Boolean;
var
  DotNetRoot: String;
  RegPath: String;
begin
  Result := False;
  DotNetRoot := GetEnv('DOTNET_ROOT');
  if (DotNetRoot <> '') and DirHasPrefix(AddBackslash(DotNetRoot) + 'shared\Microsoft.WindowsDesktop.App', '8.') then
  begin
    Result := True;
    Exit;
  end;
  if DirHasPrefix(ExpandConstant('{commonpf64}\dotnet\shared\Microsoft.WindowsDesktop.App'), '8.') then
  begin
    Result := True;
    Exit;
  end;
  RegPath := 'SOFTWARE\dotnet\Setup\InstalledVersions\x64\sharedfx\Microsoft.WindowsDesktop.App';
  if RegValuesHavePrefix(HKLM32, RegPath, '8.') or RegValuesHavePrefix(HKLM64, RegPath, '8.') then
    Result := True;
end;

function HasWinAppRuntime17(): Boolean;
var
  Names: TArrayOfString;
  I: Integer;
  LowerName: String;
begin
  Result := False;
  if RegGetSubkeyNames(HKCU, 'Software\Classes\Local Settings\Software\Microsoft\Windows\CurrentVersion\AppModel\Repository\Packages', Names) then
  begin
    for I := 0 to GetArrayLength(Names) - 1 do
    begin
      LowerName := Lowercase(Names[I]);
      if (Pos('microsoft.windowsappruntime.1.7_', LowerName) = 1) and (Pos('_x64__', LowerName) > 0) then
      begin
        Result := True;
        Exit;
      end;
    end;
  end;
end;

procedure InitializeWizard();
begin
  DownloadPage := CreateDownloadPage('正在补装系统运行库', '检测到缺少运行环境，正在从微软官方按需下载...', nil);
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  ResultCode: Integer;
begin
  Result := True;
  if CurPageID = wpReady then
  begin
    NeedDotNet := not HasDotNet8Desktop();
    NeedWinAppSdk := not HasWinAppRuntime17();
    if NeedDotNet or NeedWinAppSdk then
    begin
      DownloadPage.Clear;
      if NeedDotNet then
        DownloadPage.Add('https://aka.ms/dotnet/8.0/windowsdesktop-runtime-win-x64.exe', 'dotnet8-desktop-x64.exe', '');
      if NeedWinAppSdk then
        DownloadPage.Add('https://aka.ms/windowsappsdk/1.7/latest/windowsappruntimeinstall-x64.exe', 'winappruntime17-x64.exe', '');
      DownloadPage.Show;
      try
        DownloadPage.Download;
        if NeedDotNet then
          Exec(ExpandConstant('{tmp}\dotnet8-desktop-x64.exe'), '/install /quiet /norestart', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
        if NeedWinAppSdk then
          Exec(ExpandConstant('{tmp}\winappruntime17-x64.exe'), '--quiet', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
      except
        MsgBox('在线下载微软运行库失败，安装完成后请手动安装 .NET 8 Desktop 与 Windows App Runtime 1.7。', mbInformation, MB_OK);
      finally
        DownloadPage.Hide;
      end;
    end;
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  AppDir: String;
begin
  if CurStep = ssPostInstall then
  begin
    AppDir := RemoveBackslashUnlessRoot(ExpandConstant('{app}'));
    if (PrevInstallDir <> '') and (CompareText(PrevInstallDir, AppDir) <> 0) then
      MigrateLegacyDataFrom(PrevInstallDir);
    MigrateLegacyDataFrom(AppDir);
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  RoamingDir: String;
  LocalDir: String;
  AppDir: String;
begin
  if CurUninstallStep = usUninstall then
  begin
    CloseRunningMigotoStudio();
  end
  else if CurUninstallStep = usPostUninstall then
  begin
    AppDir := ExpandConstant('{app}');
    if DirExists(AddBackslash(AppDir) + 'app') then DelTree(AddBackslash(AppDir) + 'app', True, True, True);
    if DirExists(AddBackslash(AppDir) + 'native') then DelTree(AddBackslash(AppDir) + 'native', True, True, True);

    if not UninstallSilent then
    begin
      RoamingDir := ExpandConstant('{userappdata}\MigotoStudio');
      LocalDir := ExpandConstant('{localappdata}\MigotoStudio');
      if DirExists(RoamingDir) or DirExists(LocalDir) or DirExists(AddBackslash(AppDir) + 'data') or DirExists(AddBackslash(AppDir) + 'cache') then
      begin
        if MsgBox(
          '是否同时彻底删除 MigotoStudio 的全部用户配置、游戏库记录与本地组件缓存？' + #13#10#13#10 +
          '• 是(Y)：彻底清理全部数据与缓存（零残留）' + #13#10 +
          '• 否(N，默认)：保留用户配置，方便今后换目录重装自动延续',
          mbConfirmation,
          MB_YESNO or MB_DEFBUTTON2
        ) = IDYES then
        begin
          if DirExists(RoamingDir) then DelTree(RoamingDir, True, True, True);
          if DirExists(LocalDir) then DelTree(LocalDir, True, True, True);
          if DirExists(AddBackslash(AppDir) + 'data') then DelTree(AddBackslash(AppDir) + 'data', True, True, True);
          if DirExists(AddBackslash(AppDir) + 'cache') then DelTree(AddBackslash(AppDir) + 'cache', True, True, True);
        end;
      end;
    end;

    RemoveDir(AppDir);
  end;
end;
