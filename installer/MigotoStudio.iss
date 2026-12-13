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
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
OutputDir=..\dist
OutputBaseFilename=MigotoStudio-Setup-win-x64
SetupIconFile=..\app-winui3\Assets\MigotoStudio.ico
Compression=lzma2/fast
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "创建桌面快捷方式"; GroupDescription: "附加任务:"

[Files]
Source: "..\dist\portable\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "启动 {#MyAppName}"; Flags: nowait postinstall skipifsilent

[Code]
var
  DownloadPage: TDownloadWizardPage;
  NeedDotNet: Boolean;
  NeedWinAppSdk: Boolean;

function HasDotNet8Desktop(): Boolean;
var
  FindRec: TFindRec;
  SearchDir: string;
begin
  Result := False;
  SearchDir := ExpandConstant('{commonpf64}\dotnet\shared\Microsoft.WindowsDesktop.App\8.*');
  if FindFirst(SearchDir, FindRec) then
  begin
    Result := True;
    FindClose(FindRec);
  end;
end;

function HasWinAppRuntime17(): Boolean;
var
  Names: TArrayOfString;
  I: Integer;
begin
  Result := False;
  if RegGetSubkeyNames(HKLM, 'SOFTWARE\Microsoft\WindowsAppRuntime\1.7', Names) or
     RegGetSubkeyNames(HKCU, 'SOFTWARE\Microsoft\WindowsAppRuntime\1.7', Names) then
  begin
    Result := True;
    Exit;
  end;
  if RegGetSubkeyNames(HKCU, 'Software\Classes\Local Settings\Software\Microsoft\Windows\CurrentVersion\AppModel\Repository\Packages', Names) then
  begin
    for I := 0 to GetArrayLength(Names) - 1 do
    begin
      if Pos('Microsoft.WindowsAppRuntime.1.7_', Names[I]) = 1 then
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
