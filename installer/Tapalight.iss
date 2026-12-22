; Per-user installer: no administrator rights.
#define Version "0.1.0"

[Setup]
AppId={{7C1B7C2E-6C55-4E0B-9E43-2B7C9B1A5D41}
AppName=Tapalight
AppVersion={#Version}
AppPublisher=an1uk
AppPublisherURL=https://github.com/an1uk/tapalight
DefaultDirName={localappdata}\Programs\Tapalight
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=TapalightSetup
SetupIconFile=..\src\Tapalight\tapalight.ico
UninstallDisplayIcon={app}\Tapalight.exe
Compression=lzma2
SolidCompression=yes
CloseApplications=no

[Files]
Source: "..\dist\app\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{autoprograms}\Tapalight"; Filename: "{app}\Tapalight.exe"

[Run]
Filename: "{app}\Tapalight.exe"; Description: "Start Tapalight"; Flags: postinstall nowait skipifsilent

[Code]
var
  KeepLighting: Boolean;

function RunApp(const Parameters: String): Integer;
var
  Code: Integer;
begin
  if Exec(ExpandConstant('{app}\Tapalight.exe'), Parameters, '', SW_HIDE, ewWaitUntilTerminated, Code) then
    Result := Code
  else
    Result := -1;
end;

{ An upgrade first asks the running app to restore the keypad and exit. }
function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if FileExists(ExpandConstant('{app}\Tapalight.exe')) then
    RunApp('--quit');
end;

{ Before any file is removed: take our hooks out, then restore the keypad. }
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Data, Reason: String;
  Text: AnsiString;
  Choice: Integer;
begin
  Data := ExpandConstant('{localappdata}\Tapalight');
  if CurUninstallStep = usUninstall then
  begin
    while RunApp('--disconnect-all') <> 0 do
    begin
      Reason := 'A settings file could not be changed.';
      if LoadStringFromFile(Data + '\last-error.txt', Text) then
        Reason := String(Text);
      Choice := SuppressibleMsgBox(Reason + #13#10#13#10 +
        'Retry, or Ignore to uninstall anyway and remove the tapalight-hook entries yourself.',
        mbError, MB_ABORTRETRYIGNORE, IDIGNORE);
      if Choice = IDABORT then
        Abort;
      if Choice = IDIGNORE then
        Break;
    end;
    KeepLighting := RunApp('--quit') <> 0;
  end;
  if CurUninstallStep = usPostUninstall then
  begin
    RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'Tapalight');
    DeleteFile(Data + '\connections.json');
    DeleteFile(Data + '\last-error.txt');
    DeleteFile(Data + '\probe.txt');
    if not KeepLighting then
      DeleteFile(Data + '\lighting.json');
    RemoveDir(Data);
  end;
end;
