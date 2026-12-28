; Inno Setup 7. cmake/Package.cmake passes AppVersion, SourceDir, OutputDir and IconFile.

#define AppName "HyprWin"
#define AppExe "hyprwin.exe"

[Setup]
; Never change AppId: it identifies an installed copy. src/update/update.cpp has it too.
AppId={{46938C77-FEAE-4616-A87E-3A9942F8975C}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=ThrowTop
AppPublisherURL=https://github.com/ThrowTop/hyprwin
VersionInfoVersion={#AppVersion}
SetupArchitecture=x64
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.22000
PrivilegesRequired=admin
DefaultDirName={autopf}\{#AppName}
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
WizardStyle=modern dynamic
SetupIconFile={#IconFile}
UninstallDisplayIcon={app}\{#AppExe}
; Without the version: the updater only keeps DisplayVersion current.
UninstallDisplayName={#AppName}
; PrepareToInstall ends HyprWin; it has no window that could be asked to close.
CloseApplications=no
OutputDir={#OutputDir}
OutputBaseFilename=HyprWin-Setup
Compression=lzma2/max
SolidCompression=yes

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion

[Tasks]
Name: "startup"; Description: "Start HyprWin when I sign in, without asking for administrator rights"

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"

[Run]
Filename: "{app}\{#AppExe}"; Parameters: "--startup on"; Tasks: startup; Flags: runhidden
Filename: "{app}\{#AppExe}"; Parameters: "--startup off"; Tasks: not startup; Flags: runhidden
Filename: "{app}\{#AppExe}"; Description: "Launch {#AppName}"; Flags: nowait postinstall runascurrentuser

[UninstallRun]
Filename: "{app}\{#AppExe}"; Parameters: "--startup off"; Flags: runhidden; RunOnceId: "startup"

[UninstallDelete]
Type: filesandordirs; Name: "{app}\.hyprwin-update"

[Code]
// An empty folder means every copy, also a portable one: only one HyprWin can run at a time.
procedure StopHyprWin(Folder: String);
var
  Locator, Service, Processes, Process: Variant;
  I: Integer;
  Stopped: Boolean;
begin
  Stopped := False;
  try
    Locator := CreateOleObject('WbemScripting.SWbemLocator');
    Service := Locator.ConnectServer('.', 'root\CIMV2');
    Processes := Service.ExecQuery('SELECT * FROM Win32_Process WHERE Name = ''{#AppExe}''');
    for I := 0 to Processes.Count - 1 do
    begin
      Process := Processes.ItemIndex(I);
      if not VarIsNull(Process.ExecutablePath) then
        if CompareText(Copy(Process.ExecutablePath, 1, Length(Folder)), Folder) = 0 then
        begin
          Process.Terminate();
          Stopped := True;
        end;
    end;
  except
    Log('Stopping {#AppName} failed: ' + GetExceptionMessage);
  end;
  // Windows releases a program's files a moment after it ends.
  if Stopped then
    Sleep(1000);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  StopHyprWin('');
  Result := '';
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Data: String;
begin
  if CurUninstallStep = usUninstall then
    StopHyprWin(ExpandConstant('{app}\'))
  else if CurUninstallStep = usPostUninstall then
  begin
    Data := ExpandConstant('{userappdata}\{#AppName}');
    if UninstallSilent or not DirExists(Data) then
      Exit;
    if MsgBox('Also delete your {#AppName} settings?' + #13#10#13#10 +
        'This deletes everything in:' + #13#10 + Data + #13#10#13#10 +
        'A config folder you chose yourself is kept.',
        mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
    begin
      DelTree(Data, True, True, True);
      // src/win/app.cpp: the chosen config folder.
      RegDeleteValue(HKCU, 'Software\HyprWin\ConfigFolders', ExpandConstant('{app}'));
      RegDeleteKeyIfEmpty(HKCU, 'Software\HyprWin\ConfigFolders');
      RegDeleteKeyIfEmpty(HKCU, 'Software\HyprWin');
    end;
  end;
end;
