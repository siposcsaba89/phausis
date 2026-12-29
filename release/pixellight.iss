#ifndef ProgramFolder
  #error Give the folder made by "cmake --install" with /DProgramFolder=...
#endif
#define MainProgram ProgramFolder + "\pixellight.exe"
#define ProgramVersion GetStringFileInfo(MainProgram, "ProductVersion")
#define Publisher GetStringFileInfo(MainProgram, "CompanyName")

[Setup]
AppId={{D526A6D2-6E26-4FF0-B8DB-A82F0DBC23CA}
AppName=PixelLight
AppVersion={#ProgramVersion}
AppPublisher={#Publisher}
AppCopyright={#GetStringFileInfo(MainProgram, "LegalCopyright")}
VersionInfoVersion={#GetVersionNumbersString(MainProgram)}
PrivilegesRequired=lowest
MinVersion=10.0
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
DefaultDirName={localappdata}\Programs\PixelLight
DisableDirPage=no
DisableProgramGroupPage=yes
CloseApplications=no
SetupMutex=PixelLightSetup
SetupIconFile=..\clients\desktop\icon\pixellight.ico
UninstallDisplayIcon={app}\pixellight.exe
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
OutputBaseFilename=PixelLight-{#ProgramVersion}-setup

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"; LicenseFile: "LICENCE.txt"
Name: "hu"; MessagesFile: "compiler:Languages\Hungarian.isl"; LicenseFile: "LICENCE.hu.txt"

[CustomMessages]
en.InUse=PixelLight is running. Close its window, and also the AI programs that use PixelLight, then try again.
hu.InUse=A PixelLight fut. Zárd be az ablakát, és azokat az AI-programokat is, amelyek a PixelLightot használják, majd próbáld újra.
en.DataFolder=PixelLight keeps your edits and settings in this folder. Choose another one for the program.
hu.DataFolder=A PixelLight ebben a mappában tartja a módosításaidat és a beállításaidat. Válassz másikat a programnak.

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#ProgramFolder}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{autoprograms}\PixelLight"; Filename: "{app}\pixellight.exe"
Name: "{autodesktop}\PixelLight"; Filename: "{app}\pixellight.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\pixellight.exe"; Description: "{cm:LaunchProgram,PixelLight}"; Flags: nowait postinstall skipifsilent

[Code]
const
  ListFile = '{app}\installed-files.txt';

var
  OldFiles: TStringList;

function IsInUse(const FileName: String): Boolean;
var
  Stream: TFileStream;
begin
  Result := False;
  if FileExists(FileName) then
    try
      Stream := TFileStream.Create(FileName, fmOpenReadWrite or fmShareDenyNone);
      Stream.Free;
    except
      Result := True;
    end;
end;

function IsRunning: Boolean;
begin
  Result := IsInUse(ExpandConstant('{app}\pixellight.exe')) or IsInUse(ExpandConstant('{app}\pixellight-cli.exe'))
    or IsInUse(ExpandConstant('{app}\pixellight-mcp.exe'));
end;

function WaitUntilClosed(Silent: Boolean): Boolean;
begin
  Result := not IsRunning;
  while not Result and not Silent do
  begin
    if MsgBox(CustomMessage('InUse'), mbError, MB_RETRYCANCEL) = IDCANCEL then
      Exit;
    Result := not IsRunning;
  end;
end;

function IsInside(const Folder, Parent: String): Boolean;
begin
  Result := Pos(Lowercase(AddBackslash(Parent)), Lowercase(AddBackslash(Folder))) = 1;
end;

function NextButtonClick(Page: Integer): Boolean;
begin
  Result := (Page <> wpSelectDir) or not (IsInside(WizardDirValue, ExpandConstant('{localappdata}\PixelLight'))
    or IsInside(WizardDirValue, GetEnv('LOCALAPPDATA') + '\PixelLight'));
  if not Result then
    SuppressibleMsgBox(CustomMessage('DataFolder'), mbError, MB_OK, IDOK);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  if not WaitUntilClosed(WizardSilent) then
    Result := CustomMessage('InUse');
end;

function InitializeUninstall: Boolean;
begin
  Result := WaitUntilClosed(UninstallSilent);
end;

procedure DeleteLeftovers;
var
  NewFiles: TStringList;
  Name: String;
  I: Integer;
begin
  NewFiles := TStringList.Create;
  NewFiles.LoadFromFile(ExpandConstant(ListFile));
  for I := 0 to OldFiles.Count - 1 do
  begin
    Name := OldFiles[I];
    if (Name <> '') and (Pos('..', Name) = 0) and (Pos(':', Name) = 0) and (NewFiles.IndexOf(Name) < 0) then
    begin
      StringChangeEx(Name, '/', '\', True);
      Name := ExpandConstant('{app}\') + Name;
      DeleteFile(Name);
      RemoveDir(ExtractFileDir(Name));
    end;
  end;
  NewFiles.Free;
end;

procedure CurStepChanged(Step: TSetupStep);
begin
  if (Step = ssInstall) and FileExists(ExpandConstant(ListFile)) then
  begin
    OldFiles := TStringList.Create;
    OldFiles.LoadFromFile(ExpandConstant(ListFile));
  end;
  if (Step = ssPostInstall) and (OldFiles <> nil) then
    DeleteLeftovers;
end;
