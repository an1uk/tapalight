; Per-user installer: no administrator rights.
#define Version "0.2.0"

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
SetupIconFile=..\src\app\tapalight.ico
UninstallDisplayIcon={app}\Tapalight.exe
Compression=lzma2
SolidCompression=yes
CloseApplications=no

; What 0.1.0, which was built on .NET, left in the install folder and nothing here overwrites.
[InstallDelete]
#define Removed
#sub DeleteRemoved
  #define Entry Trim(FileRead(Removed))
  #if Entry != ""
Type: filesandordirs; Name: "{app}\{#Entry}"
  #endif
#endsub
#for {Removed = FileOpen(AddBackslash(SourcePath) + "removed-in-0.2.txt"); Removed && !FileEof(Removed); ""} DeleteRemoved
#if !Removed
  #error removed-in-0.2.txt could not be read
#endif
#expr FileClose(Removed)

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
    DeleteFile(Data + '\config.json');
    DeleteFile(Data + '\config.damaged.json');
    { Half-written files, which nothing reads. }
    DelTree(Data + '\*.tmp', False, True, False);
    { If the keypad could not be restored, a later install needs these to put the lighting back. }
    if not KeepLighting then
    begin
      DeleteFile(Data + '\lighting.json');
      DeleteFile(Data + '\lighting2.json');
      DeleteFile(Data + '\looks.json');
      DelTree(Data + '\looks.json.damaged-*', False, True, False);
    end;
    RemoveDir(Data);
  end;
end;
