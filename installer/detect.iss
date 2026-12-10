{ Game detection: Steam first, then GOG. Included from cocfix.iss inside [Code].
  A folder qualifies only when <game>\Engine\CoCMainWin32.exe exists (same layout for Steam and GOG).
  Test aids, honoured in every mode: /STEAMPATH=<dir> replaces the registry SteamPath,
  /GOGPATH=<dir> replaces the GOG registry "path" (the game root), /DETECTRESULT=<file> writes
  edition=Steam|GOG|none and dir=<Engine folder> and exits 0 before anything is installed. }

const
  SteamAppId = '22340';
  GogProductId = '1189711155';
  GameExe = 'CoCMainWin32.exe';

var
  DetectDone: Boolean;
  DetectedEdition: String;
  DetectedDir: String;

function RemoveTrailingSlash(const S: String): String;
begin
  Result := S;
  while (Length(Result) > 3) and (Result[Length(Result)] = '\') do
    Delete(Result, Length(Result), 1);
end;

function HasGameExe(const EngineDir: String): Boolean;
begin
  Result := (EngineDir <> '') and FileExists(AddBackslash(EngineDir) + GameExe);
end;

{ Only the current VDF format ("path" key inside each numbered entry) is read; the pre-2021 format, where an
  entry is a bare "1"  "<path>" line, is skipped.
  Value of a `"key"  "value"` line, or '' when the line is another key. Backslash pairs are collapsed. }
function VdfValue(const Line, Key: String): String;
var
  S: String;
  P: Integer;
begin
  Result := '';
  S := Trim(Line);
  if CompareText(Copy(S, 1, Length(Key) + 2), '"' + Key + '"') <> 0 then
    Exit;
  S := Copy(S, Length(Key) + 3, MaxInt);
  P := Pos('"', S);
  if P = 0 then
    Exit;
  S := Copy(S, P + 1, MaxInt);
  P := Pos('"', S);
  if P = 0 then
    Exit;
  Result := Copy(S, 1, P - 1);
  StringChangeEx(Result, '\\', '\', True);
end;

function FindVdfValue(const FileName, Key: String): String;
var
  Lines: TArrayOfString;
  I: Integer;
begin
  Result := '';
  if not LoadStringsFromFile(FileName, Lines) then
    Exit;
  for I := 0 to GetArrayLength(Lines) - 1 do
  begin
    Result := VdfValue(Lines[I], Key);
    if Result <> '' then
      Exit;
  end;
end;

{ Engine folder of the game in one Steam library, or ''. }
function SteamEngineInLibrary(const Library: String): String;
var
  Apps, InstallDir: String;
begin
  Result := '';
  Apps := AddBackslash(Library) + 'steamapps\';
  InstallDir := FindVdfValue(Apps + 'appmanifest_' + SteamAppId + '.acf', 'installdir');
  if InstallDir = '' then
    Exit;
  if HasGameExe(Apps + 'common\' + InstallDir + '\Engine') then
    Result := Apps + 'common\' + InstallDir + '\Engine';
end;

function DetectSteam: String;
var
  SteamRoot, Vdf: String;
  Lines: TArrayOfString;
  I: Integer;
begin
  Result := '';
  SteamRoot := ExpandConstant('{param:STEAMPATH|}');
  if SteamRoot = '' then
    if not RegQueryStringValue(HKCU, 'Software\Valve\Steam', 'SteamPath', SteamRoot) then
      Exit;
  StringChangeEx(SteamRoot, '/', '\', True);
  SteamRoot := RemoveTrailingSlash(SteamRoot);
  Result := SteamEngineInLibrary(SteamRoot);
  if Result <> '' then
    Exit;
  Vdf := AddBackslash(SteamRoot) + 'steamapps\libraryfolders.vdf';
  if not LoadStringsFromFile(Vdf, Lines) then
    Exit;
  for I := 0 to GetArrayLength(Lines) - 1 do
  begin
    Vdf := VdfValue(Lines[I], 'path');
    if Vdf <> '' then
    begin
      Result := SteamEngineInLibrary(RemoveTrailingSlash(Vdf));
      if Result <> '' then
        Exit;
    end;
  end;
end;

function DetectGog: String;
var
  GameRoot: String;
begin
  Result := '';
  GameRoot := ExpandConstant('{param:GOGPATH|}');
  if GameRoot = '' then
    if not RegQueryStringValue(HKLM32, 'SOFTWARE\GOG.com\Games\' + GogProductId, 'path', GameRoot) then
      Exit;
  GameRoot := RemoveTrailingSlash(GameRoot);
  GameRoot := AddBackslash(GameRoot) + 'Engine';
  if HasGameExe(GameRoot) then
    Result := GameRoot;
end;

procedure RunDetection;
begin
  if DetectDone then
    Exit;
  DetectDone := True;
  DetectedEdition := 'none';
  DetectedDir := DetectSteam;
  if DetectedDir <> '' then
    DetectedEdition := 'Steam'
  else
  begin
    DetectedDir := DetectGog;
    if DetectedDir <> '' then
      DetectedEdition := 'GOG';
  end;
end;

{ Default install folder: the Engine folder of the first valid game, or '' when none is found. }
function GameEngineDir(Param: String): String;
begin
  RunDetection;
  Result := DetectedDir;
end;

function DetectedEditionName: String;
begin
  RunDetection;
  Result := DetectedEdition;
end;
