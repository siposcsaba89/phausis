#ifndef ProgramFolder
  #error Give the folder made by "cmake --install" with /DProgramFolder=...
#endif
#define MainProgram ProgramFolder + "\phausis.exe"
#define ProgramVersion GetStringFileInfo(MainProgram, "ProductVersion")
#define Publisher GetStringFileInfo(MainProgram, "CompanyName")

[Setup]
AppId={{474BF17A-8814-461F-A61E-9EDAD0BFB95D}
AppName=Phausis RAW
AppVersion={#ProgramVersion}
AppPublisher={#Publisher}
AppComments=RAW photo editor
AppCopyright={#GetStringFileInfo(MainProgram, "LegalCopyright")}
VersionInfoVersion={#GetVersionNumbersString(MainProgram)}
PrivilegesRequired=lowest
MinVersion=10.0
#ifdef Arm64
ArchitecturesAllowed=arm64
ArchitecturesInstallIn64BitMode=arm64
#else
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
#endif
DefaultDirName={localappdata}\Programs\Phausis
DisableDirPage=no
DisableProgramGroupPage=yes
CloseApplications=no
SetupMutex=PhausisSetup
SetupIconFile=..\clients\desktop\icon\phausis.ico
UninstallDisplayIcon={app}\phausis.exe
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
#ifdef Arm64
OutputBaseFilename=Phausis-{#ProgramVersion}-arm64-setup
#else
OutputBaseFilename=Phausis-{#ProgramVersion}-setup
#endif

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"; LicenseFile: "LICENCE.txt"
Name: "hu"; MessagesFile: "compiler:Languages\Hungarian.isl"; LicenseFile: "LICENCE.hu.txt"

[CustomMessages]
en.InUse=Phausis is running. Close its window, and also the AI programs that use Phausis, then try again.
hu.InUse=A Phausis fut. Zárd be az ablakát, és azokat az AI-programokat is, amelyek a Phausist használják, majd próbáld újra.
en.DataFolder=Phausis keeps your edits and settings in this folder. Choose another one for the program.
hu.DataFolder=A Phausis ebben a mappában tartja a módosításaidat és a beállításaidat. Válassz másikat a programnak.
en.DeleteData=Phausis is removed. Do you also want to delete its settings, logs and caches in this folder?%n%n%1%n%nYour edits, presets and looks and the list of imported photos are kept in any case.
hu.DeleteData=A Phausis eltávolítva. Törlöd a beállításait, a naplóit és a gyorsítótárait is ebből a mappából?%n%n%1%n%nA módosításaid, a stílusaid, a megtanult színvilágok és az importált fotók listája mindenképpen megmaradnak.
en.Kept=These are kept in %1:%n%n%2%nEdits beside your photos (.phausis.json) are kept too.
hu.Kept=Ezek megmaradtak itt: %1%n%n%2%nA fotóid melletti módosítások (.phausis.json) is megmaradtak.
en.NothingKept=The settings, logs and caches are deleted. Edits beside your photos (.phausis.json) are kept.
hu.NothingKept=A beállítások, a naplók és a gyorsítótárak törölve. A fotóid melletti módosítások (.phausis.json) megmaradtak.

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#ProgramFolder}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{autoprograms}\Phausis RAW"; Filename: "{app}\phausis.exe"
Name: "{autodesktop}\Phausis RAW"; Filename: "{app}\phausis.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\phausis.exe"; Description: "{cm:LaunchProgram,Phausis RAW}"; Flags: nowait postinstall skipifsilent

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
  Result := IsInUse(ExpandConstant('{app}\phausis.exe')) or IsInUse(ExpandConstant('{app}\phausis-cli.exe'))
    or IsInUse(ExpandConstant('{app}\phausis-mcp.exe'));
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
  Result := (Page <> wpSelectDir) or not (IsInside(WizardDirValue, ExpandConstant('{localappdata}\Phausis'))
    or IsInside(WizardDirValue, GetEnv('LOCALAPPDATA') + '\Phausis'));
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

function IsRealFolder(const Folder: String): Boolean;
var
  Found: TFindRec;
begin
  Result := FindFirst(Folder, Found);
  if Result then
  begin
    Result := (Found.Attributes and FILE_ATTRIBUTE_DIRECTORY <> 0) and (Found.Attributes and FILE_ATTRIBUTE_REPARSE_POINT = 0);
    FindClose(Found);
  end;
end;

procedure DeleteDatabase(const FileName: String);
begin
  DeleteFile(FileName);
  DeleteFile(FileName + '-wal');
  DeleteFile(FileName + '-shm');
  DeleteFile(FileName + '-journal');
end;

procedure DeleteWritten(const FileName: String);
begin
  DeleteFile(FileName);
  DeleteFile(FileName + '.tmp');
  DeleteFile(FileName + '.phausis-old');
end;

procedure DeleteSettingsAndCaches(const Folder: String);
begin
  DeleteWritten(Folder + '\settings.json');
  DeleteWritten(Folder + '\exports.json');
  DeleteFile(Folder + '\settings.lock');
  DeleteFile(Folder + '\phausis.lock');
  DeleteDatabase(Folder + '\thumbnails.db');
  DeleteDatabase(Folder + '\catalogue.db');
  { DelTree removes a link, but nothing behind it }
  DelTree(Folder + '\logs', True, True, True);
  DelTree(Folder + '\kernels', True, True, True);
  RemoveDir(Folder);
end;

function NamesIn(const Folder: String): String;
var
  Found: TFindRec;
begin
  Result := '';
  if FindFirst(Folder + '\*', Found) then
  begin
    repeat
      if (Found.Name <> '.') and (Found.Name <> '..') then
        Result := Result + Found.Name + #13#10;
    until not FindNext(Found);
    FindClose(Found);
  end;
end;

procedure CurUninstallStepChanged(Step: TUninstallStep);
var
  Folder: String;
begin
  if (Step <> usPostUninstall) or UninstallSilent or (GetEnv('LOCALAPPDATA') = '') then
    Exit;
  Folder := GetEnv('LOCALAPPDATA') + '\Phausis';
  if not IsRealFolder(Folder) then
    Exit;
  if MsgBox(FmtMessage(CustomMessage('DeleteData'), [Folder]), mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
    DeleteSettingsAndCaches(Folder);
  if DirExists(Folder) then
    MsgBox(FmtMessage(CustomMessage('Kept'), [Folder, NamesIn(Folder)]), mbInformation, MB_OK)
  else
    MsgBox(CustomMessage('NothingKept'), mbInformation, MB_OK);
end;
