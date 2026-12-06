; The Windows installer, built by build-windows.sh from the bundle it has just
; made. Per user and without administrator rights, into
; %LOCALAPPDATA%\Programs\Lumeo, as Windows apps that update themselves out of
; band do: the core only needs the account it runs as, the same as on Linux.
;
; Uninstalling leaves %LOCALAPPDATA%\Lumeo alone: that is the library and the
; downloads, and a reinstall should find them.

#ifndef Version
  #error Run as: iscc /DVersion=X.Y.Z[-beta.N] /DFileVersion=X.Y.Z lumeo.iss
#endif

[Setup]
; Fixed for good: it is how Windows knows a new version is this app.
AppId={{82158435-1197-4765-B0B6-5BC91DBFB79F}
AppName=Lumeo
AppVersion={#Version}
; Without it the setup file's own version resource reads 0.0.0.0. Numbers
; only, so a beta gives its release's.
VersionInfoVersion={#FileVersion}
AppPublisher=Lumeo
DefaultDirName={autopf}\Lumeo
DisableProgramGroupPage=yes
DisableDirPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
; Explorer has to be told that "Open with" has a new entry.
ChangesAssociations=yes
CloseApplications=force
RestartApplications=no
OutputDir=..\dist
OutputBaseFilename=lumeo-{#Version}-windows-x86_64-setup
SetupIconFile=lumeo.ico
UninstallDisplayIcon={app}\bin\lumeo.exe
LicenseFile=..\LICENSE
WizardStyle=modern
SolidCompression=yes

[Tasks]
Name: desktopicon; Description: "{cm:CreateDesktopIcon}"; Flags: unchecked

; The Flutter client's layout before 0.1.79-beta.11, which an update over it
; would otherwise leave beside bin\.
[InstallDelete]
Type: files; Name: "{app}\lumeo.exe"
Type: files; Name: "{app}\lumeo-core.exe"
Type: files; Name: "{app}\*.dll"
Type: filesandordirs; Name: "{app}\data"

; What yt-dlp updating itself can leave beside its new copy.
[UninstallDelete]
Type: files; Name: "{app}\bin\yt-dlp.exe.*"

[Files]
Source: "..\dist\bundle\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Lumeo"; Filename: "{app}\bin\lumeo.exe"
Name: "{autodesktop}\Lumeo"; Filename: "{app}\bin\lumeo.exe"; Tasks: desktopicon

; "Open with Lumeo" for the containers the Linux desktop entry claims. Offered,
; not taken: no extension is made to open with Lumeo by default.
[Registry]
Root: HKA; Subkey: "Software\Classes\Applications\lumeo.exe"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "Lumeo"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Applications\lumeo.exe\shell\open\command"; ValueType: string; ValueData: """{app}\bin\lumeo.exe"" ""%1"""
Root: HKA; Subkey: "Software\Classes\Applications\lumeo.exe\SupportedTypes"; ValueType: string; ValueName: ".mkv"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\lumeo.exe\SupportedTypes"; ValueType: string; ValueName: ".mp4"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\lumeo.exe\SupportedTypes"; ValueType: string; ValueName: ".m4v"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\lumeo.exe\SupportedTypes"; ValueType: string; ValueName: ".webm"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\lumeo.exe\SupportedTypes"; ValueType: string; ValueName: ".mov"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\lumeo.exe\SupportedTypes"; ValueType: string; ValueName: ".avi"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\lumeo.exe\SupportedTypes"; ValueType: string; ValueName: ".wmv"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\lumeo.exe\SupportedTypes"; ValueType: string; ValueName: ".flv"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\lumeo.exe\SupportedTypes"; ValueType: string; ValueName: ".mpg"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\lumeo.exe\SupportedTypes"; ValueType: string; ValueName: ".ts"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\lumeo.exe\SupportedTypes"; ValueType: string; ValueName: ".ogv"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\lumeo.exe\SupportedTypes"; ValueType: string; ValueName: ".3gp"; ValueData: ""
; lumeo:// title links, which the share page's Open button hands over.
Root: HKA; Subkey: "Software\Classes\lumeo"; ValueType: string; ValueData: "URL:Lumeo"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\lumeo"; ValueType: string; ValueName: "URL Protocol"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\lumeo\DefaultIcon"; ValueType: string; ValueData: """{app}\bin\lumeo.exe"",0"
Root: HKA; Subkey: "Software\Classes\lumeo\shell\open\command"; ValueType: string; ValueData: """{app}\bin\lumeo.exe"" ""%1"""

[Run]
Filename: "{app}\bin\lumeo.exe"; Description: "{cm:LaunchProgram,Lumeo}"; Flags: nowait postinstall skipifsilent

[Code]
// Closing the window hides Lumeo to the tray, so Restart Manager alone leaves
// lumeo.exe holding bin\*.dll during an upgrade or uninstall. Stopping
// lumeo.exe closes the core's stdin pipe so lumeo-core.exe exits cleanly first.
procedure StopRunning;
var
  ResultCode: Integer;
begin
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM lumeo.exe', '',
    SW_HIDE, ewWaitUntilTerminated, ResultCode);
  Sleep(500);
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM lumeo-core.exe', '',
    SW_HIDE, ewWaitUntilTerminated, ResultCode);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  StopRunning;
  Result := '';
end;

function InitializeUninstall(): Boolean;
begin
  StopRunning;
  Result := True;
end;

// The app writes its own login entry (Settings, General); it goes with the app.
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usPostUninstall then
    RegDeleteValue(HKEY_CURRENT_USER,
      'Software\Microsoft\Windows\CurrentVersion\Run', 'Lumeo');
end;
