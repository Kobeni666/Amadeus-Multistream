; Inno Setup 6.3+ installer for the amadeus OBS Studio plugin.
;
; Build (from the repo root, after Package-Windows.ps1):
;   iscc installer\setup.iss /DAppVersion=0.1.0 /DStageDir=C:\path\to\release\RelWithDebInfo\amadeus
;
; StageDir is the folder produced by `cmake --install`: it holds bin\64bit\amadeus.dll and data\ .
; Silent install:  setup.exe /VERYSILENT /OBSDIR="D:\OBS Portable"   (without /OBSDIR the first
; detected installation is used).

#define AppName "Amadeus StreamSuite"
#define PluginName "amadeus"
#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#ifndef BuildTag
  #define BuildTag "dev"
#endif
#ifndef StageDir
  #define StageDir "..\release\RelWithDebInfo\amadeus"
#endif

[Setup]
; Unique id: never change it, upgrades and the uninstaller depend on it.
AppId={{6F1D2B6E-4C1A-4B7B-9E0B-3A5D8C7E2F41}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion} ({#BuildTag})
AppPublisher=Amadeus Contributors
VersionInfoVersion={#AppVersion}
VersionInfoDescription={#AppName} Setup
VersionInfoProductName={#AppName}
; The plugin goes into the OBS folder; {app} only keeps the uninstaller.
DefaultDirName={autopf}\{#AppName}
DisableDirPage=yes
DisableProgramGroupPage=yes
CreateAppDir=yes
UninstallFilesDir={app}
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Program Files\obs-studio is not writable without elevation.
PrivilegesRequired=admin
OutputDir=..\release
OutputBaseFilename={#PluginName}-{#AppVersion}-{#BuildTag}-windows-x64-setup
Compression=lzma2/ultra
SolidCompression=yes
WizardStyle=modern
; Icon of setup.exe (Explorer), of the wizard window and of the uninstaller. Path is relative to this file.
SetupIconFile=..\assets\amadeus.ico
UninstallDisplayIcon={uninstallexe}
LicenseFile=..\LICENSE
SetupLogging=yes
; OBS is checked explicitly (see [Code]); do not let Setup kill it behind the user's back.
CloseApplications=no
RestartApplications=no
UninstallDisplayName={#AppName}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"

[Files]
Source: "{#StageDir}\bin\64bit\{#PluginName}.dll"; DestDir: "{code:GetObsRoot}\obs-plugins\64bit"; Flags: ignoreversion
; OBS looks for resources in data\obs-plugins\<module name>, and the module name is the DLL
; name ("amadeus"), so the folder must be called exactly like the DLL.
Source: "{#StageDir}\data\*"; DestDir: "{code:GetObsRoot}\data\obs-plugins\{#PluginName}"; Flags: ignoreversion recursesubdirs createallsubdirs

[CustomMessages]
english.PageTitle=OBS Studio installation
english.PageSubtitle=Choose where the plugin will be installed.
english.PageIntro=Select the OBS Studio installation that should receive the plugin:
english.PageNoneFound=No OBS Studio installation was detected. Pick the OBS folder manually (for example an OBS Portable folder).
english.KindRegistry=OBS Studio (standard install)
english.KindSteam=OBS Studio (Steam)
english.KindDefault=OBS Studio (default folder)
english.KindPrevious=OBS Studio (previous amadeus install)
english.KindCommandLine=OBS Studio (command line /OBSDIR)
english.OtherFolder=Another folder / OBS Portable:
english.Browse=Browse...
english.BrowsePrompt=Select the OBS Studio folder (the one that contains bin\64bit\obs64.exe)
english.InvalidRoot=That folder does not look like an OBS Studio installation.%n%nIt must contain bin\64bit\obs64.exe.
english.ObsRunning=OBS Studio (obs64.exe) is running.%n%nClose OBS Studio and click Retry, or Cancel to abort.
english.ObsRunningNext=OBS Studio (obs64.exe) is running.%n%nClose it before continuing: the plugin cannot be copied while OBS is open.
english.ObsRunningSilent=OBS Studio (obs64.exe) is running. Close it and run the installer again.
english.NoObsSilent=No OBS Studio installation was found. Use /OBSDIR="<folder>".
english.ReadyTarget=OBS Studio folder:
english.ReadyDll=Plugin:
english.ReadyData=Resources:
spanish.PageTitle=Instalación de OBS Studio
spanish.PageSubtitle=Elige dónde se instalará el plugin.
spanish.PageIntro=Selecciona la instalación de OBS Studio que recibirá el plugin:
spanish.PageNoneFound=No se detectó ninguna instalación de OBS Studio. Elige la carpeta de OBS manualmente (por ejemplo una carpeta de OBS Portable).
spanish.KindRegistry=OBS Studio (instalación estándar)
spanish.KindSteam=OBS Studio (Steam)
spanish.KindDefault=OBS Studio (carpeta por defecto)
spanish.KindPrevious=OBS Studio (instalación previa de amadeus)
spanish.KindCommandLine=OBS Studio (línea de comandos /OBSDIR)
spanish.OtherFolder=Otra carpeta / OBS Portable:
spanish.Browse=Examinar...
spanish.BrowsePrompt=Selecciona la carpeta de OBS Studio (la que contiene bin\64bit\obs64.exe)
spanish.InvalidRoot=Esa carpeta no parece una instalación de OBS Studio.%n%nDebe contener bin\64bit\obs64.exe.
spanish.ObsRunning=OBS Studio (obs64.exe) se está ejecutando.%n%nCierra OBS Studio y pulsa Reintentar, o Cancelar para abortar.
spanish.ObsRunningNext=OBS Studio (obs64.exe) se está ejecutando.%n%nCiérralo antes de continuar: el plugin no se puede copiar mientras OBS está abierto.
spanish.ObsRunningSilent=OBS Studio (obs64.exe) se está ejecutando. Ciérralo y vuelve a ejecutar el instalador.
spanish.NoObsSilent=No se encontró ninguna instalación de OBS Studio. Usa /OBSDIR="<carpeta>".
spanish.ReadyTarget=Carpeta de OBS Studio:
spanish.ReadyDll=Plugin:
spanish.ReadyData=Recursos:

[Code]
type
  TObsInstall = record
    Root: String;
    Kind: String; // already localized caption
  end;

var
  Installs: array of TObsInstall;
  ObsPage: TInputOptionWizardPage;
  ManualEdit: TNewEdit;
  ManualButton: TNewButton;
  SelectedRoot: String;

const
  OBS_EXE = 'bin\64bit\obs64.exe';

// ---- paths ------------------------------------------------------------------------------------

function NormalizePath(const S: String): String;
var
  P: String;
begin
  P := Trim(S);
  StringChangeEx(P, '/', '\', True);
  // "C:\a\\b" can come out of hand-edited registry values
  while Pos('\\', P) > 1 do
    StringChangeEx(P, '\\', '\', True);
  if (Length(P) > 3) and (P[Length(P)] = '\') then
    Delete(P, Length(P), 1);
  Result := P;
end;

function IsObsRoot(const Root: String): Boolean;
begin
  Result := (Root <> '') and FileExists(AddBackslash(Root) + OBS_EXE);
end;

procedure AddInstall(const RawRoot, Kind: String);
var
  Root: String;
  I, N: Integer;
begin
  Root := NormalizePath(RawRoot);
  if not IsObsRoot(Root) then
    Exit;
  for I := 0 to GetArrayLength(Installs) - 1 do
    if CompareText(Installs[I].Root, Root) = 0 then
      Exit; // same folder found by two methods: keep the first (highest priority) label
  N := GetArrayLength(Installs);
  SetArrayLength(Installs, N + 1);
  Installs[N].Root := Root;
  Installs[N].Kind := Kind;
end;

// ---- detection ---------------------------------------------------------------------------------

// 1) HKLM\SOFTWARE\OBS Studio (default value = install folder; written by the official installer)
procedure DetectRegistry;
var
  V: String;
begin
  if RegQueryStringValue(HKLM64, 'SOFTWARE\OBS Studio', '', V) then
    AddInstall(V, CustomMessage('KindRegistry'));
  if RegQueryStringValue(HKLM32, 'SOFTWARE\OBS Studio', '', V) then
    AddInstall(V, CustomMessage('KindRegistry'));
  if RegQueryStringValue(HKCU, 'SOFTWARE\OBS Studio', '', V) then
    AddInstall(V, CustomMessage('KindRegistry'));
end;

// Returns the first two double-quoted tokens of a VDF line ("key" "value"), unescaping \\ and \".
function ParseVdfPair(const Line: String; var Key, Value: String): Boolean;
var
  Tokens: array[0..1] of String;
  Count, I: Integer;
  InQuote: Boolean;
  Cur: String;
  C: Char;
begin
  Result := False;
  Count := 0;
  InQuote := False;
  Cur := '';
  I := 1;
  while (I <= Length(Line)) and (Count < 2) do
  begin
    C := Line[I];
    if InQuote then
    begin
      if (C = '\') and (I < Length(Line)) then
      begin
        Cur := Cur + Line[I + 1]; // \\ -> \   and   \" -> "
        I := I + 1;
      end
      else if C = '"' then
      begin
        Tokens[Count] := Cur;
        Count := Count + 1;
        InQuote := False;
      end
      else
        Cur := Cur + C;
    end
    else if C = '"' then
    begin
      InQuote := True;
      Cur := '';
    end
    else if (C = '/') and (I < Length(Line)) and (Line[I + 1] = '/') then
      Break; // comment
    I := I + 1;
  end;
  if Count = 2 then
  begin
    Key := Tokens[0];
    Value := Tokens[1];
    Result := True;
  end;
end;

function IsAllDigits(const S: String): Boolean;
var
  I: Integer;
begin
  Result := S <> '';
  for I := 1 to Length(S) do
    if (S[I] < '0') or (S[I] > '9') then
      Result := False;
end;

// Adds <library>\steamapps\common\OBS Studio when it holds obs64.exe.
procedure TrySteamLibrary(const Library: String);
begin
  if Library <> '' then
    AddInstall(AddBackslash(NormalizePath(Library)) + 'steamapps\common\OBS Studio', CustomMessage('KindSteam'));
end;

// libraryfolders.vdf: modern format  "path"  "D:\\SteamLibrary"  inside numbered blocks;
// old format  "1"  "D:\\SteamLibrary".
procedure ParseLibraryFolders(const FileName: String);
var
  Lines: TArrayOfString;
  I: Integer;
  Key, Value: String;
begin
  if not FileExists(FileName) then
    Exit;
  if not LoadStringsFromFile(FileName, Lines) then
    Exit;
  for I := 0 to GetArrayLength(Lines) - 1 do
    if ParseVdfPair(Lines[I], Key, Value) then
      if (CompareText(Key, 'path') = 0) or (IsAllDigits(Key) and (Length(Value) > 2) and (Value[2] = ':')) then
        TrySteamLibrary(Value);
end;

// 2) Steam: HKCU\Software\Valve\Steam\SteamPath + libraryfolders.vdf
procedure DetectSteam;
var
  SteamPath: String;
begin
  if not RegQueryStringValue(HKCU, 'Software\Valve\Steam', 'SteamPath', SteamPath) then
    if not RegQueryStringValue(HKLM32, 'SOFTWARE\Valve\Steam', 'InstallPath', SteamPath) then
      Exit;
  SteamPath := NormalizePath(SteamPath);
  if SteamPath = '' then
    Exit;
  TrySteamLibrary(SteamPath); // the Steam folder itself is always a library
  ParseLibraryFolders(AddBackslash(SteamPath) + 'config\libraryfolders.vdf');
  ParseLibraryFolders(AddBackslash(SteamPath) + 'steamapps\libraryfolders.vdf'); // older Steam builds
end;

// 3) Usual folders
procedure DetectDefaults;
begin
  AddInstall(ExpandConstant('{commonpf64}\obs-studio'), CustomMessage('KindDefault'));
  AddInstall(ExpandConstant('{commonpf64}\OBS Studio'), CustomMessage('KindDefault'));
  AddInstall(ExpandConstant('{commonpf32}\obs-studio'), CustomMessage('KindDefault'));
end;

procedure DetectAll;
var
  Cmd, Previous: String;
begin
  SetArrayLength(Installs, 0);
  Cmd := ExpandConstant('{param:OBSDIR|}');
  if Cmd <> '' then
    AddInstall(Cmd, CustomMessage('KindCommandLine'));
  DetectRegistry;
  DetectSteam;
  DetectDefaults;
  Previous := GetPreviousData('ObsRoot', '');
  if Previous <> '' then
    AddInstall(Previous, CustomMessage('KindPrevious'));
end;

// ---- OBS running check ------------------------------------------------------------------------

function IsProcessRunning(const ExeName: String): Boolean;
var
  OutFile: String;
  Output: AnsiString;
  ResultCode: Integer;
begin
  Result := False;
  OutFile := ExpandConstant('{tmp}\amadeus-proc.txt');
  DeleteFile(OutFile);
  // tasklist CSV lines start with "obs64.exe"; "INFO: No tasks..." otherwise (any language).
  if Exec(ExpandConstant('{cmd}'),
          '/C tasklist /FI "IMAGENAME eq ' + ExeName + '" /FO CSV /NH > "' + OutFile + '" 2>&1',
          '', SW_HIDE, ewWaitUntilTerminated, ResultCode) then
    if LoadStringFromFile(OutFile, Output) then
      Result := Pos('"' + LowerCase(ExeName) + '"', LowerCase(String(Output))) > 0;
  DeleteFile(OutFile);
end;

// ---- wizard page -------------------------------------------------------------------------------

function ManualIndex: Integer;
begin
  Result := GetArrayLength(Installs); // the "other folder" option comes after the detected ones
end;

procedure UpdateManualControls;
var
  Enabled: Boolean;
begin
  Enabled := ObsPage.Values[ManualIndex];
  ManualEdit.Enabled := Enabled;
  ManualButton.Enabled := Enabled;
end;

procedure OptionClickCheck(Sender: TObject);
begin
  UpdateManualControls;
end;

procedure BrowseClick(Sender: TObject);
var
  Dir: String;
begin
  Dir := ManualEdit.Text;
  if BrowseForFolder(CustomMessage('BrowsePrompt'), Dir, False) then
    ManualEdit.Text := Dir;
end;

procedure InitializeWizard;
var
  I: Integer;
  ListBottom: Integer;
  Intro: String;
begin
  DetectAll;

  if GetArrayLength(Installs) > 0 then
    Intro := CustomMessage('PageIntro')
  else
    Intro := CustomMessage('PageNoneFound');

  ObsPage := CreateInputOptionPage(wpLicense, CustomMessage('PageTitle'), CustomMessage('PageSubtitle'),
                                   Intro, True, False);
  for I := 0 to GetArrayLength(Installs) - 1 do
    ObsPage.Add(Installs[I].Kind + ' - ' + Installs[I].Root);
  ObsPage.Add(CustomMessage('OtherFolder'));

  // The option list leaves room for the manual folder row underneath.
  ListBottom := ObsPage.Surface.Height - ScaleY(30);
  ObsPage.CheckListBox.Height := ListBottom - ObsPage.CheckListBox.Top;
  ObsPage.CheckListBox.OnClickCheck := @OptionClickCheck;

  ManualButton := TNewButton.Create(ObsPage);
  ManualButton.Parent := ObsPage.Surface;
  ManualButton.Caption := CustomMessage('Browse');
  ManualButton.Width := ScaleX(90);
  ManualButton.Height := ScaleY(23);
  ManualButton.Left := ObsPage.Surface.Width - ManualButton.Width;
  ManualButton.Top := ListBottom + ScaleY(4);
  ManualButton.OnClick := @BrowseClick;

  ManualEdit := TNewEdit.Create(ObsPage);
  ManualEdit.Parent := ObsPage.Surface;
  ManualEdit.Left := 0;
  ManualEdit.Top := ListBottom + ScaleY(5);
  ManualEdit.Width := ManualButton.Left - ScaleX(8);

  if GetArrayLength(Installs) > 0 then
    ObsPage.Values[0] := True // best match first: registry, then Steam, then defaults
  else
    ObsPage.Values[ManualIndex] := True;
  UpdateManualControls;

  // Silent / command-line installs have no page: take the first detection (or /OBSDIR).
  if GetArrayLength(Installs) > 0 then
    SelectedRoot := Installs[0].Root
  else
    SelectedRoot := '';
end;

function ResolveSelection(var ErrorMsg: String): Boolean;
var
  I: Integer;
  Root: String;
begin
  Result := False;
  ErrorMsg := '';
  for I := 0 to GetArrayLength(Installs) - 1 do
    if ObsPage.Values[I] then
    begin
      SelectedRoot := Installs[I].Root;
      Result := True;
      Exit;
    end;
  Root := NormalizePath(ManualEdit.Text);
  if IsObsRoot(Root) then
  begin
    SelectedRoot := Root;
    Result := True;
  end
  else
    ErrorMsg := CustomMessage('InvalidRoot');
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Err: String;
begin
  Result := True;
  if CurPageID = ObsPage.ID then
  begin
    if not ResolveSelection(Err) then
    begin
      MsgBox(Err, mbError, MB_OK);
      Result := False;
      Exit;
    end;
    if IsProcessRunning('obs64.exe') then
    begin
      MsgBox(CustomMessage('ObsRunningNext'), mbError, MB_OK);
      Result := False;
    end;
  end;
end;

function GetObsRoot(Param: String): String;
begin
  Result := SelectedRoot;
end;

// Last gate before copying: OBS locks the plugin DLL while it is open.
function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if not IsObsRoot(SelectedRoot) then
  begin
    Result := CustomMessage('NoObsSilent');
    Exit;
  end;
  while IsProcessRunning('obs64.exe') do
  begin
    if WizardSilent then
    begin
      Result := CustomMessage('ObsRunningSilent');
      Exit;
    end;
    if MsgBox(CustomMessage('ObsRunning'), mbError, MB_RETRYCANCEL) = IDCANCEL then
    begin
      Result := CustomMessage('ObsRunningSilent');
      Exit;
    end;
  end;
end;

function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo, MemoComponentsInfo,
  MemoGroupInfo, MemoTasksInfo: String): String;
begin
  Result := CustomMessage('ReadyTarget') + NewLine + Space + SelectedRoot + NewLine + NewLine +
            CustomMessage('ReadyDll') + NewLine + Space + SelectedRoot + '\obs-plugins\64bit\{#PluginName}.dll' +
            NewLine + NewLine +
            CustomMessage('ReadyData') + NewLine + Space + SelectedRoot + '\data\obs-plugins\{#PluginName}\';
end;

procedure RegisterPreviousData(PreviousDataKey: Integer);
begin
  SetPreviousData(PreviousDataKey, 'ObsRoot', SelectedRoot);
end;

// ---- uninstall -----------------------------------------------------------------------------------

function InitializeUninstall: Boolean;
begin
  Result := True;
  while IsProcessRunning('obs64.exe') do
    if MsgBox(CustomMessage('ObsRunning'), mbError, MB_RETRYCANCEL) = IDCANCEL then
    begin
      Result := False;
      Exit;
    end;
end;
