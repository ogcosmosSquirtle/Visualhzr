; =============================================================================
;  Visualhzr - Windows installer (Inno Setup 6)
;
;  Built by CI:  iscc /DAppVersion=0.1.0 /DBuildId=main-abc1234 /DArtDir=<artefacts> Visualhzr.iss
;  <artefacts> = build/plugins/Visualhzr/Visualhzr_artefacts/Release  (has VST3\ and Standalone\)
;
;  What it does
;   - VST3  -> C:\Program Files\Common Files\VST3\Visualhzr.vst3   (the folder every
;             Windows DAW scans: FL Studio, Ableton Live, Cubase, Studio One, Reaper,
;             Bitwig, Cakewalk...)
;   - optional extra copy of the VST3 into a folder of your choice
;   - Standalone app -> C:\Program Files\Visualhzr  (+ Start menu / desktop shortcut)
;   - finds which DAWs are installed and says, for each one, how to make it rescan
; =============================================================================

#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#ifndef BuildId
  #define BuildId "local"
#endif
#ifndef ArtDir
  #define ArtDir "..\..\build\plugins\Visualhzr\Visualhzr_artefacts\Release"
#endif
#ifndef OutDir
  #define OutDir "Output"
#endif

#define AppName "Visualhzr"
#define Publisher "Visualhzr"
#define Home "https://github.com/ogcosmosSquirtle/Visualhzr"

[Setup]
AppId={{6F1B7C2E-3D4A-4B8E-9A61-56C1D2E7A9F3}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
VersionInfoVersion={#AppVersion}
; who made this and what it is: a file that says nothing of itself is the first thing that antivirus programs distrust
VersionInfoDescription={#AppName} installer ({#BuildId})
VersionInfoCompany={#Publisher}
VersionInfoCopyright=Copyright (c) 2026 {#Publisher}
VersionInfoProductName={#AppName}
VersionInfoProductVersion={#AppVersion}
VersionInfoOriginalFileName=Visualhzr-Setup-{#AppVersion}.exe
AppPublisher={#Publisher}
AppPublisherURL={#Home}
AppSupportURL={#Home}/issues
AppUpdatesURL={#Home}
AppCopyright=Copyright (c) 2026 {#Publisher}
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
OutputDir={#OutDir}
OutputBaseFilename=Visualhzr-Setup-{#AppVersion}
; not compressed: antivirus programs then see the very files that get installed, instead of one block that nothing can be
; told of (which is what malware hides in, and what they take it for).  The download is a zip anyway
Compression=none
SolidCompression=no
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
; the DAW or the app may have the plugin open: say which program it is and offer to close it, instead of leaving a mix of
; old and new files behind.  Never by force: a project that was not saved would be lost
CloseApplications=yes
CloseApplicationsFilter=*.exe,*.dll,*.vst3
RestartApplications=no
; tell Windows to refresh icons (taskbar / Start menu keep showing the old or a blank icon otherwise)
ChangesAssociations=yes
UninstallDisplayName={#AppName} (VST3 + Standalone)
UninstallDisplayIcon={app}\Visualhzr.exe
SetupLogging=yes
SetupIconFile=..\..\resources\icon\visualhzr.ico
WizardSmallImageFile=..\..\resources\icon\wizard_small.bmp,..\..\resources\icon\wizard_small_2x.bmp

[Types]
Name: "full";   Description: "Everything (VST3 plugin + Standalone app)"
Name: "plugin"; Description: "Only the VST3 plugin (for your DAW)"
Name: "custom"; Description: "Choose"; Flags: iscustom

[Components]
Name: "vst3";       Description: "VST3 plugin - FL Studio, Ableton Live, Cubase, Studio One, Reaper, Bitwig, Cakewalk..."; Types: full plugin custom
Name: "standalone"; Description: "Standalone app - works without a DAW (reacts to Windows sounds: YouTube, Spotify, podcasts)"; Types: full custom

[Tasks]
Name: "vst3extra";   Description: "Also copy the VST3 into another folder (if your DAW uses its own VST3 folder)"; Components: vst3; Flags: unchecked
Name: "desktopicon"; Description: "Desktop shortcut for the Standalone app"; Components: standalone

[Files]
; VST3 bundle -> the standard VST3 folder (all DAWs look here)
Source: "{#ArtDir}\VST3\Visualhzr.vst3\*"; DestDir: "{commoncf64}\VST3\Visualhzr.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
; optional second copy
Source: "{#ArtDir}\VST3\Visualhzr.vst3\*"; DestDir: "{code:GetExtraVst3Dir}\Visualhzr.vst3"; Components: vst3; Tasks: vst3extra; Flags: ignoreversion recursesubdirs createallsubdirs
; Standalone
Source: "{#ArtDir}\Standalone\Visualhzr.exe"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\Visualhzr.exe"; Components: standalone
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\Visualhzr.exe"; Components: standalone; Tasks: desktopicon

[Run]
Filename: "{app}\Visualhzr.exe"; Description: "Open the Visualhzr Standalone app now"; Components: standalone; Flags: nowait postinstall skipifsilent unchecked

[InstallDelete]
; everything of an older version goes first (no stale files, no stale shortcuts).  Themes and settings live in the user's
; AppData and stay.  (It used to start the old uninstaller, hidden: to an antivirus program, an unknown file that starts
; another one out of sight)
Type: filesandordirs; Name: "{commoncf64}\VST3\Visualhzr.vst3"
; ...and the extra copy, where it was put last time (an old one there could be the one that the DAW loads)
Type: filesandordirs; Name: "{code:GetLastVst3Dir}\Visualhzr.vst3"; Check: LastHadExtraCopy
Type: filesandordirs; Name: "{code:GetExtraVst3Dir}\Visualhzr.vst3"; Tasks: vst3extra
Type: files; Name: "{app}\Visualhzr.exe"
Type: filesandordirs; Name: "{group}"
Type: files; Name: "{autodesktop}\{#AppName}.lnk"

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\Visualhzr.vst3"

[Code]
var
  ExtraDirPage: TInputDirWizardPage;
  DawPage: TOutputMsgMemoWizardPage;
  DawSummary: String;

function GetExtraVst3Dir (Param: String): String;
begin
  Result := ExtraDirPage.Values[0];
end;

// where the extra copy went last time (Documents\VST3 is what was always proposed)
function GetLastVst3Dir (Param: String): String;
begin
  Result := GetPreviousData ('ExtraVst3Dir', ExpandConstant ('{userdocs}\VST3'));
end;

procedure RegisterPreviousData (PreviousDataKey: Integer);
begin
  if WizardIsTaskSelected ('vst3extra') then
    SetPreviousData (PreviousDataKey, 'ExtraVst3Dir', ExtraDirPage.Values[0]);
end;

function DirMatches (const Pattern: String): Boolean;
var
  FindRec: TFindRec;
begin
  Result := False;
  if FindFirst (Pattern, FindRec) then
  begin
    try
      repeat
        if (FindRec.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0 then
        begin
          Result := True;
          Exit;
        end;
      until not FindNext (FindRec);
    finally
      FindClose (FindRec);
    end;
  end;
end;

function Found (const Patterns: array of String): Boolean;
var
  i: Integer;
begin
  Result := False;
  for i := 0 to GetArrayLength (Patterns) - 1 do
    if DirMatches (ExpandConstant (Patterns[i])) then
    begin
      Result := True;
      Exit;
    end;
end;

procedure AddDaw (const Name, Tip: String);
begin
  DawSummary := DawSummary + '- ' + Name + ': ' + Tip + #13#10;
end;

procedure DetectDaws;
begin
  DawSummary := '';
  if Found (['{commonpf64}\Image-Line\FL Studio*', '{commonpf32}\Image-Line\FL Studio*']) then
    AddDaw ('FL Studio', 'Options > Manage plugins > Find installed plugins. Then click the star next to Visualhzr (it is listed under Installed > Effects > VST3) so it shows up in the mixer''s plugin menu.');
  if Found (['{commonpf64}\Ableton\Live*', '{commonappdata}\Ableton\Live*']) then
    AddDaw ('Ableton Live', 'Preferences > Plug-Ins: turn on "Use VST3 Plug-In System Folders" and press Rescan. Visualhzr is under Plug-Ins > Visualhzr.');
  if Found (['{commonpf64}\REAPER*']) then
    AddDaw ('REAPER', 'Options > Preferences > Plug-ins > VST > Re-scan. Then FX browser > VST3.');
  if Found (['{commonpf64}\Steinberg\Cubase*', '{commonpf64}\Steinberg\Nuendo*']) then
    AddDaw ('Cubase / Nuendo', 'Studio > VST Plug-in Manager > Rescan.');
  if Found (['{commonpf64}\PreSonus\Studio One*', '{commonpf64}\Fender\Studio One*']) then
    AddDaw ('Studio One', 'Options > Locations > VST Plug-Ins > Reset Blocklist, then restart Studio One.');
  if Found (['{commonpf64}\Bitwig Studio*']) then
    AddDaw ('Bitwig Studio', 'it rescans by itself on start (Settings > Locations).');
  if Found (['{commonpf64}\Cakewalk*', '{commonpf64}\BandLab\Cakewalk*']) then
    AddDaw ('Cakewalk', 'Preferences > File > VST Settings > Scan.');
  if DawSummary = '' then
    DawSummary := '- No DAW found in the usual places. Any DAW that supports VST3 will find Visualhzr after a plugin rescan.' + #13#10;
end;

const
  UninstallKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{6F1B7C2E-3D4A-4B8E-9A61-56C1D2E7A9F3}_is1';

// "0.1.23" -> 23 (the build number); -1 if unknown
function BuildOf (const V: String): Integer;
var
  P: Integer;
  Rest: String;
begin
  Result := -1;
  Rest := V;
  P := Pos ('.', Rest);
  if P = 0 then Exit;
  Rest := Copy (Rest, P + 1, Length (Rest));
  P := Pos ('.', Rest);
  if P = 0 then Exit;
  Result := StrToIntDef (Copy (Rest, P + 1, Length (Rest)), -1);
end;

function InstalledVersion: String;
begin
  Result := '';
  if IsWin64 and RegQueryStringValue (HKLM64, UninstallKey, 'DisplayVersion', Result) then Exit;
  if RegQueryStringValue (HKLM, UninstallKey, 'DisplayVersion', Result) then Exit;
  RegQueryStringValue (HKCU, UninstallKey, 'DisplayVersion', Result);
end;

// only a copy that an installer of ours made is removed, never one that somebody put there by hand
function LastHadExtraCopy: Boolean;
var
  Tasks: String;
begin
  Tasks := '';
  if not (IsWin64 and RegQueryStringValue (HKLM64, UninstallKey, 'Inno Setup: Selected Tasks', Tasks)) then
    RegQueryStringValue (HKLM, UninstallKey, 'Inno Setup: Selected Tasks', Tasks);
  Result := Pos ('vst3extra', Tasks) > 0;
end;

// running an old installer by mistake (they all used to have the same name) would put an
// older build over a newer one: say so and let the user stop
function InitializeSetup: Boolean;
var
  Installed: String;
begin
  Result := True;
  Installed := InstalledVersion;
  if (Installed <> '') and (BuildOf (Installed) > BuildOf ('{#AppVersion}')) and (BuildOf ('{#AppVersion}') >= 0) then
    Result := MsgBox ('A newer Visualhzr is installed (' + Installed + ').' + #13#10 +
                      'This installer has an older one ({#AppVersion}).' + #13#10#13#10 +
                      'Install the older version anyway?', mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES;
end;

procedure InitializeWizard;
begin
  ExtraDirPage := CreateInputDirPage (wpSelectTasks,
    'Extra VST3 folder', 'Where else should the VST3 be copied?',
    'Every DAW already scans C:\Program Files\Common Files\VST3. Pick another folder only if your DAW is set to a custom VST3 folder. If you chose one last time, choose the same: the copy in it is replaced.',
    False, '');
  ExtraDirPage.Add ('');
  ExtraDirPage.Values[0] := GetLastVst3Dir ('');
  DetectDaws;
  DawPage := CreateOutputMsgMemoPage (wpInstalling,
    'Make your DAW find Visualhzr', 'Rescan the plugins once in your DAW',
    'DAWs found on this computer, and where to rescan:',
    DawSummary + #13#10 + 'Then put Visualhzr on the master (or any track): it starts measuring at once.');
end;

function ShouldSkipPage (PageID: Integer): Boolean;
begin
  Result := ((PageID = ExtraDirPage.ID) and not WizardIsTaskSelected ('vst3extra'))
         or ((PageID = DawPage.ID) and not WizardIsComponentSelected ('vst3'));
end;
