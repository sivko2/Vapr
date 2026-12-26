; Vapr - Private Browser: Windows 11 installer (Inno Setup 6).
; Built by the CMake target "installer", which passes:
;   /DSourceDir=<folder with Vapr.exe, Qt runtime and engine>
;   /DVersionFile=<generated vapr_version.iss with VaprVersion and VaprBuild>

#ifdef VersionFile
  #include VersionFile
#endif

#ifndef VaprVersion
  #define VaprVersion "0.5"
#endif

#ifndef VaprBuild
  #define VaprBuild "0"
#endif

#ifndef SourceDir
  #define SourceDir "..\build\deploy"
#endif

#define VaprName "Vapr"
#define VaprFullName "Vapr - Private Browser"
#define VaprPublisher "Pronic Apps, Roman Verhovšek s.p."
#define VaprExe "Vapr.exe"
#define VaprAppId "7A65ED82-E110-4C81-8C66-C8587BC1B346"

[Setup]
AppId={{{#VaprAppId}}
AppName={#VaprFullName}
AppVersion={#VaprVersion}-b{#VaprBuild}
AppVerName={#VaprFullName} v{#VaprVersion}-b{#VaprBuild}
AppPublisher={#VaprPublisher}
AppCopyright=Copyright © {#GetDateTimeString('yyyy', '', '')} {#VaprPublisher}
VersionInfoVersion={#VaprVersion}.{#VaprBuild}.0
VersionInfoProductName={#VaprFullName}
VersionInfoCompany={#VaprPublisher}
VersionInfoDescription={#VaprFullName} Setup
DefaultDirName={autopf}\{#VaprName}
DisableDirPage=yes
DefaultGroupName={#VaprName}
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.22000
OutputBaseFilename=VaprSetup-v{#VaprVersion}-b{#VaprBuild}
SetupIconFile=..\resources\icons\vapr.ico
UninstallDisplayIcon={app}\{#VaprExe}
UninstallDisplayName={#VaprFullName}
WizardStyle=modern
WizardSmallImageFile=wizard-small-100.bmp,wizard-small-125.bmp,wizard-small-150.bmp,wizard-small-175.bmp,wizard-small-200.bmp
Compression=lzma2/max
SolidCompression=yes
CloseApplications=no
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Messages]
; Short texts: the window is lower than usual
english.SelectTasksLabel2=Select the additional tasks, then click Next.
english.FinishedHeadingLabel=[name] is installed
english.FinishedLabel=Start it from the Start menu.
english.FinishedLabelNoIcons=Start it from the Start menu.

[Tasks]
; No group title: it would push the check box out of the low window
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; Flags: unchecked

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\{#VaprName}"; Filename: "{app}\{#VaprExe}"; Comment: "{#VaprFullName}"
Name: "{autodesktop}\{#VaprName}"; Filename: "{app}\{#VaprExe}"; Comment: "{#VaprFullName}"; Tasks: desktopicon

[Run]
; "Run Vapr" on the last page: unchecked by default, started with the installer's administrator rights
Filename: "{app}\{#VaprExe}"; Description: "Run Vapr"; Flags: postinstall nowait skipifsilent unchecked

[UninstallDelete]
Type: dirifempty; Name: "{app}"

[Code]
const
  // Insert-after value that places a window above all non-topmost windows
  HWND_TOPMOST = -1;
  // SetWindowPos flags: keep the size and position
  SWP_NOSIZE = $0001;
  SWP_NOMOVE = $0002;
  // Registry key holding everything Vapr keeps: settings, trust list, bookmarks, VPN profiles
  SETTINGS_KEY = 'Software\Vapr\Vapr';
  // Parent key of the settings
  COMPANY_KEY = 'Software\Vapr';
  // Space around the icon in the upper right corner, in points
  ICON_SPACING = 10;
  // Height of the wizard in percent of the usual height
  HEIGHT_PERCENT = 60;

function SetWindowPos(hWnd: HWND; hWndInsertAfter: HWND; X, Y, cx, cy: Integer; uFlags: UINT): BOOL;
  external 'SetWindowPos@user32.dll stdcall';

// Keeps a setup window above all other windows.
procedure MakeTopmost(Handle: HWND);
begin
  SetWindowPos(Handle, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOSIZE or SWP_NOMOVE);
end;

// Closes a running Vapr: first politely (its sessions are shredded), then by force.
procedure StopVapr(ExePath: String);
var
  ResultCode: Integer;
begin
  if FileExists(ExePath) then
  begin
    Exec(ExePath, '--quit', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
    Sleep(2500);
  end;
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /T /IM {#VaprExe}', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  Sleep(500);
end;

// Returns the uninstall command of an installed Vapr, or an empty string.
function InstalledUninstaller(): String;
var
  Key: String;
begin
  Result := '';
  Key := 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{' + '{#VaprAppId}' + '}_is1';
  if not RegQueryStringValue(HKLM, Key, 'UninstallString', Result) then
  begin
    RegQueryStringValue(HKCU, Key, 'UninstallString', Result);
  end;
end;

// True when the command line contains the given switch.
function HasSwitch(Name: String): Boolean;
var
  I: Integer;
begin
  Result := False;
  for I := 1 to ParamCount do
  begin
    if CompareText(ParamStr(I), Name) = 0 then
    begin
      Result := True;
    end;
  end;
end;

// Places the icon in the upper right corner with the same space above, below and beside it.
procedure PlaceIcon();
var
  Side: Integer;
begin
  Side := WizardForm.MainPanel.Height - 2 * ScaleY(ICON_SPACING);
  WizardForm.WizardSmallBitmapImage.Stretch := True;
  WizardForm.WizardSmallBitmapImage.SetBounds(
    WizardForm.MainPanel.Width - Side - ScaleX(ICON_SPACING), ScaleY(ICON_SPACING), Side, Side);
end;

// Lowers the wizard to a part of its usual height; the pages and buttons follow through their anchors.
procedure ReduceHeight();
var
  Removed: Integer;
begin
  Removed := WizardForm.Height * (100 - HEIGHT_PERCENT) div 100;
  WizardForm.Height := WizardForm.Height - Removed;
  WizardForm.Top := WizardForm.Top + Removed div 2;
end;

procedure InitializeWizard();
begin
  ReduceHeight();
  PlaceIcon();
  MakeTopmost(WizardForm.Handle);
end;

// Moves the "Run Vapr" check box right below the text of the last page.
procedure PlaceRunList();
begin
  // One line only (without "Click Finish to exit Setup"), so the check box fits below it
  WizardForm.FinishedLabel.Caption := 'Start it from the Start menu, or run it now:';
  WizardForm.AdjustLabelHeight(WizardForm.FinishedHeadingLabel);
  WizardForm.FinishedLabel.Top := WizardForm.FinishedHeadingLabel.Top + WizardForm.FinishedHeadingLabel.Height + ScaleY(8);
  WizardForm.AdjustLabelHeight(WizardForm.FinishedLabel);
  WizardForm.RunList.Top := WizardForm.FinishedLabel.Top + WizardForm.FinishedLabel.Height + ScaleY(8);
  WizardForm.RunList.Height := WizardForm.FinishedPage.ClientHeight - WizardForm.RunList.Top - ScaleY(4);
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  MakeTopmost(WizardForm.Handle);

  if CurPageID = wpFinished then
  begin
    PlaceRunList();
  end;
end;

// Before files are copied: stop Vapr and silently remove any installed version
// (its settings, trust list, bookmarks and VPN profiles are kept).
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Uninstaller: String;
  ResultCode: Integer;
begin
  Result := '';
  StopVapr(ExpandConstant('{app}\{#VaprExe}'));
  Uninstaller := RemoveQuotes(InstalledUninstaller());
  if (Uninstaller <> '') and FileExists(Uninstaller) then
  begin
    WizardForm.PreparingLabel.Caption := 'Removing the installed version of Vapr...';
    if not Exec(Uninstaller, '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /KEEPSETTINGS', '', SW_HIDE, ewWaitUntilTerminated, ResultCode) then
    begin
      Result := 'The installed version of Vapr could not be removed: ' + SysErrorMessage(ResultCode);
    end;
  end;
end;

procedure InitializeUninstallProgressForm();
begin
  MakeTopmost(UninstallProgressForm.Handle);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
  begin
    StopVapr(ExpandConstant('{app}\{#VaprExe}'));
  end;

  // A real uninstall also forgets the settings; an upgrade (/KEEPSETTINGS) keeps them
  if (CurUninstallStep = usPostUninstall) and not HasSwitch('/KEEPSETTINGS') then
  begin
    RegDeleteKeyIncludingSubkeys(HKCU, SETTINGS_KEY);
    RegDeleteKeyIfEmpty(HKCU, COMPANY_KEY);
  end;
end;
