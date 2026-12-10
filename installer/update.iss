{ Update check: finds the latest GitHub release, and when it is newer than the installed (else bundled) CoCFix, downloads
  its setup exe, verifies the SHA-256 listed in the release's SHA256SUMS.txt and launches it. Included from cocfix.iss
  inside [Code] after guards.iss (WriteResult, CompareCoCFixVersions) and after the ExitProcess declaration.
  Switches:
    /CHECKUPDATE      run the check and end the run: exit 10 up to date, 11 newer release launched, 7 failure.
                      Outcome text goes to /RESULTFILE= as "<code> <reason>". Nothing is installed by this run.
    /UPDATEURL=<base> replaces https://api.github.com; accepted only as http://127.0.0.1[:port] or http://localhost[:port]
                      (test aid). Any other value ends the run with exit 7 "update url not allowed".
  The exit codes come from ExitProcess: Setup honours custom exit codes only for completed installs (GetCustomSetupExitCode),
  and InitializeSetup can only choose between continuing and Setup's own exit code.
  Silent runs reach the network only through /CHECKUPDATE. The downloads use DownloadTemporaryFile, which sends Inno's own
  User-Agent (the script cannot set one) and nothing about the user or the machine. }

const
  DefaultApiBase = 'https://api.github.com';
  ReleaseApiPath = '/repos/cerwym/CoCFix/releases/latest';
  SumsAssetName = 'SHA256SUMS.txt';
  PinnedPrefix = 'https://github.com/cerwym/CoCFix/releases/download/';
  UpdateExitUpToDate = 10;
  UpdateExitLaunched = 11;
  UninstallKeyCoCFix = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{{#AppGuid}}_is1';

var
  UpdateBase: String;
  UpdateBaseIsOverride: Boolean;

{ Validates an /UPDATEURL value and returns the base (scheme, host and port, no trailing slash) in Base.
  Accepted: http://127.0.0.1 or http://localhost (exact host, any letter case), optional :port (1-65535), optional single "/".
  Rejected: other schemes, hosts (including look-alikes such as 127.0.0.1.evil.com), user info, paths, queries, fragments, backslashes. }
function ParseUpdateUrl(const Url: String; var Base: String): Boolean;
var
  Rest, Auth, Host, Port: String;
  P, I: Integer;
begin
  Result := False;
  if CompareText(Copy(Url, 1, 7), 'http://') <> 0 then
    Exit;
  Rest := Copy(Url, 8, MaxInt);
  for I := 1 to Length(Rest) do
    if Pos(Rest[I], '@\?#% ' + #9) > 0 then
      Exit;
  P := Pos('/', Rest);
  if P = 0 then
    Auth := Rest
  else
  begin
    if P <> Length(Rest) then
      Exit;
    Auth := Copy(Rest, 1, P - 1);
  end;
  Host := Auth;
  Port := '';
  P := Pos(':', Auth);
  if P > 0 then
  begin
    Host := Copy(Auth, 1, P - 1);
    Port := Copy(Auth, P + 1, MaxInt);
    if (Length(Port) < 1) or (Length(Port) > 5) then
      Exit;
    for I := 1 to Length(Port) do
      if (Port[I] < '0') or (Port[I] > '9') then
        Exit;
    if (StrToInt(Port) < 1) or (StrToInt(Port) > 65535) then
      Exit;
  end;
  if (CompareText(Host, '127.0.0.1') <> 0) and (CompareText(Host, 'localhost') <> 0) then
    Exit;
  Base := 'http://' + Lowercase(Host);
  if Port <> '' then
    Base := Base + ':' + Port;
  Result := True;
end;

{ Position of Sub in S at or after From (1-based), 0 when absent. }
function PosFrom(const Sub, S: String; From: Integer): Integer;
begin
  Result := Pos(Sub, Copy(S, From, MaxInt));
  if Result > 0 then
    Result := Result + From - 1;
end;

{ String value of the next "Key": "value" pair at or after From. From always moves past the key when it is found, so a caller
  looping on the result continues after an invalid value. False when absent or the value
  is not a plain string (escape sequences are not decoded, so a value containing a backslash counts as invalid). }
function JsonNextString(const Json, Key: String; var From: Integer; var Value: String): Boolean;
var
  P, E: Integer;
begin
  Result := False;
  Value := '';
  P := PosFrom('"' + Key + '"', Json, From);
  if P = 0 then
    Exit;
  P := P + Length(Key) + 2;
  From := P;
  while (P <= Length(Json)) and (Pos(Json[P], ' ' + #9 + #13 + #10) > 0) do
    P := P + 1;
  if (P > Length(Json)) or (Json[P] <> ':') then
    Exit;
  P := P + 1;
  while (P <= Length(Json)) and (Pos(Json[P], ' ' + #9 + #13 + #10) > 0) do
    P := P + 1;
  if (P > Length(Json)) or (Json[P] <> '"') then
    Exit;
  E := PosFrom('"', Json, P + 1);
  if E = 0 then
    Exit;
  Value := Copy(Json, P + 1, E - P - 1);
  From := E + 1;
  Result := (Value <> '') and (Pos('\', Value) = 0);
end;

{ The browser_download_url whose file name is exactly AssetName; '' when the release has no such asset. }
function JsonAssetUrl(const Json, AssetName: String): String;
var
  From, I: Integer;
  Url: String;
begin
  Result := '';
  From := 1;
  while PosFrom('"browser_download_url"', Json, From) > 0 do
    if JsonNextString(Json, 'browser_download_url', From, Url) then
    begin
      I := Length(Url);
      while (I > 0) and (Url[I] <> '/') do
        I := I - 1;
      if Copy(Url, I + 1, MaxInt) = AssetName then
      begin
        Result := Url;
        Exit;
      end;
    end;
end;

{ Hash (lowercase hex) of the "<64 hex digits><spaces>[*]<FileName>" line in SHA256SUMS.txt; '' when there is none. }
function SumsHashFor(const SumsFile, FileName: String): String;
var
  Lines: TArrayOfString;
  I, J: Integer;
  Line, Hash, Name: String;
  Valid: Boolean;
begin
  Result := '';
  if not LoadStringsFromFile(SumsFile, Lines) then
    Exit;
  for I := 0 to GetArrayLength(Lines) - 1 do
  begin
    Line := Trim(Lines[I]);
    if Length(Line) < 66 then
      Continue;
    Hash := Lowercase(Copy(Line, 1, 64));
    Valid := True;
    for J := 1 to 64 do
      if Pos(Hash[J], '0123456789abcdef') = 0 then
        Valid := False;
    if not Valid then
      Continue;
    Name := Trim(Copy(Line, 65, MaxInt));
    if (Length(Name) > 0) and (Name[1] = '*') then
      Name := Copy(Name, 2, MaxInt);
    if (Copy(Line, 65, 1) = ' ') and (Name = FileName) then
    begin
      Result := Hash;
      Exit;
    end;
  end;
end;

{ Version of the installed CoCFix (uninstall key DisplayVersion, per-user then machine-wide); the bundled version when
  none is registered or the value is not MAJOR.MINOR.PATCH. }
function CurrentCoCFixVersion: String;
var
  V: String;
begin
  Result := '{#AppVersion}';
  if not RegQueryStringValue(HKCU, UninstallKeyCoCFix, 'DisplayVersion', V) then
    if not RegQueryStringValue(HKLM, UninstallKeyCoCFix, 'DisplayVersion', V) then
      Exit;
  if CompareCoCFixVersions(V, '{#AppVersion}') <> -2 then
    Result := V;
end;

{ The text up to the first line break, for messages. }
function FirstLine(const S: String): String;
var
  P: Integer;
begin
  Result := S;
  P := Pos(#13, Result);
  if P > 0 then
    Result := Copy(Result, 1, P - 1);
  P := Pos(#10, Result);
  if P > 0 then
    Result := Copy(Result, 1, P - 1);
end;

{ Asset URLs come from the release document and are pinned. Default base: exactly
  https://github.com/cerwym/CoCFix/releases/download/<Tag>/<Name> (owner and repo compared without regard to letter case,
  since the API returns the canonical casing; tag and name compared exactly, so the exe and the sums must belong to the
  release named by tag_name). Test base (/UPDATEURL): the address must start with that base and a slash. }
function UrlAllowedForRelease(const Url, Tag, Name: String; const OverrideBase: String): Boolean;
var
  I: Integer;
begin
  Result := False;
  if OverrideBase <> '' then
  begin
    Result := Copy(Url, 1, Length(OverrideBase) + 1) = OverrideBase + '/';
    Exit;
  end;
  for I := 1 to Length(Tag) do
    if Pos(Tag[I], '/\?#% ' + #9) > 0 then
      Exit;
  if Tag = '' then
    Exit;
  Result := (CompareText(Copy(Url, 1, Length(PinnedPrefix)), PinnedPrefix) = 0) and
    (Copy(Url, Length(PinnedPrefix) + 1, MaxInt) = Tag + '/' + Name);
end;

function AssetUrlAllowed(const Url, Tag, Name: String): Boolean;
begin
  if UpdateBaseIsOverride then
    Result := UrlAllowedForRelease(Url, Tag, Name, UpdateBase)
  else
    Result := UrlAllowedForRelease(Url, Tag, Name, '');
end;

var
  UpdatePage: TDownloadWizardPage;
  UsePage: Boolean;

{ Downloads Url into Setup's temp folder as Name and checks the result against Sha256 when it is not empty (a mismatch raises an exception
  inside DownloadTemporaryFile). Returns '' on success or the error text; a file that failed is deleted. }
function DownloadChecked(const Url, Name, Sha256: String; var Path: String): String;
begin
  Result := '';
  Path := ExpandConstant('{tmp}\') + Name;
  DeleteFile(Path);
  try
    if UsePage then
    begin
      { Wizard path: the download page shows progress and has a Stop button. }
      UpdatePage.Clear;
      UpdatePage.Add(Url, Name, Sha256);
      UpdatePage.Download;
    end
    else
      { Silent /CHECKUPDATE path: DownloadTemporaryFile has no timeout or cancel; it relies on WinHTTP's defaults. }
      DownloadTemporaryFile(Url, Name, Sha256, nil);
    if not FileExists(Path) then
      Result := 'nothing was saved';
  except
    if UsePage and UpdatePage.AbortedByUser then
      Result := 'stopped by the user'
    else
      Result := FirstLine(GetExceptionMessage);
  end;
  if (Result = '') and (Sha256 <> '') and (not SameText(GetSHA256OfFile(Path), Sha256)) then
    Result := 'SHA-256 hash of the file differs from the expected value';
  if Result <> '' then
    DeleteFile(Path);
end;

{ Asks the release API. True when the release was read. Cmp is CompareCoCFixVersions(release, current):
  -1 older, 0 same, 1 newer, -2 the tag is not MAJOR.MINOR.PATCH (a suffix such as -beta1; ignored as "not newer").
  For a newer release ExeName, ExeUrl and SumsUrl name its assets. On failure Reason says why. }
function QueryLatestRelease(var Cmp: Integer; var Tag, Current, ExeName, ExeUrl, SumsUrl, Reason: String): Boolean;
var
  JsonFile, Err: String;
  Raw: AnsiString;
  Json: String;
  From: Integer;
begin
  Result := False;
  Err := DownloadChecked(UpdateBase + ReleaseApiPath, 'cocfix-release.json', '', JsonFile);
  if Err <> '' then
  begin
    Reason := 'update failed: cannot read the latest release from ' + UpdateBase + ReleaseApiPath + ': ' + Err;
    Exit;
  end;
  if not LoadStringFromFile(JsonFile, Raw) then
  begin
    Reason := 'update failed: the release information could not be read';
    Exit;
  end;
  Json := Raw;
  From := 1;
  if not JsonNextString(Json, 'tag_name', From, Tag) then
  begin
    Reason := 'update failed: the release information has no tag_name';
    Exit;
  end;
  Current := CurrentCoCFixVersion;
  Cmp := CompareCoCFixVersions(Tag, Current);
  Result := True;
  if Cmp <> 1 then
    Exit;
  Result := False;
  if Copy(Tag, 1, 1) = 'v' then
    ExeName := 'CoCFix-' + Copy(Tag, 2, MaxInt) + '-setup.exe'
  else
    ExeName := 'CoCFix-' + Tag + '-setup.exe';
  ExeUrl := JsonAssetUrl(Json, ExeName);
  SumsUrl := JsonAssetUrl(Json, SumsAssetName);
  if ExeUrl = '' then
    Reason := 'update failed: release ' + Tag + ' has no ' + ExeName + ' asset'
  else if SumsUrl = '' then
    Reason := 'update failed: release ' + Tag + ' has no ' + SumsAssetName + ' asset'
  else if (not AssetUrlAllowed(ExeUrl, Tag, ExeName)) or (not AssetUrlAllowed(SumsUrl, Tag, SumsAssetName)) then
    Reason := 'update failed: release ' + Tag + ' lists a download address that is not allowed'
  else
    Result := True;
end;

{ Downloads the sums file, then the setup exe with the hash found there as the required SHA-256 (nothing is run when
  either step fails), and starts the exe without waiting. Dir is passed as /DIR= when not empty; a silent run passes
  /VERYSILENT /SUPPRESSMSGBOXES /NORESTART. /ALLUSERS or /CURRENTUSER follows this run's install mode. Returns '' on success or the failure reason. }
function DownloadVerifyAndLaunch(const Tag, ExeName, ExeUrl, SumsUrl, Dir: String; Silent: Boolean): String;
var
  SumsFile, ExeFile, Hash, Err, Args: String;
  ResultCode: Integer;
begin
  Err := DownloadChecked(SumsUrl, 'cocfix-' + SumsAssetName, '', SumsFile);
  if Err <> '' then
  begin
    Result := 'update failed: cannot download ' + SumsAssetName + ': ' + Err;
    Exit;
  end;
  Hash := SumsHashFor(SumsFile, ExeName);
  if Hash = '' then
  begin
    Result := 'update failed: ' + SumsAssetName + ' has no SHA-256 hash for ' + ExeName;
    Exit;
  end;
  Err := DownloadChecked(ExeUrl, ExeName, Hash, ExeFile);
  if Err <> '' then
  begin
    Result := 'update failed: ' + ExeName + ' did not pass the SHA-256 hash check or could not be downloaded: ' + Err;
    Exit;
  end;
  Args := '';
  if Silent then
    Args := '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART ';
  { The child installs in the same mode as this run, so the uninstall entry stays in one hive. }
  if IsAdminInstallMode then
    Args := Args + '/ALLUSERS '
  else
    Args := Args + '/CURRENTUSER ';
  if Dir <> '' then
    Args := Args + '/DIR="' + RemoveBackslashUnlessRoot(Dir) + '"';
  { Residual risk: another process of the same user could replace ExeFile between the hash check above and this call. }
  if not Exec(ExeFile, Trim(Args), '', SW_SHOWNORMAL, ewNoWait, ResultCode) then
  begin
    DeleteFile(ExeFile);
    Result := 'update failed: ' + ExeName + ' could not be started: ' + SysErrorMessage(ResultCode);
    Exit;
  end;
  Result := '';
end;

{ Test aid: /URLTEST="<base>|<tag>|<asset name>|<url>" writes result=ok or result=denied to /RESULTFILE= and exits 0 (exit 9 without /RESULTFILE=).
  <base> is "default" (the GitHub pin) or an /UPDATEURL value. Returns True when the switch was present. }
function HandleUrlTest: Boolean;
var
  Arg, Parts: String;
  F: array[0..3] of String;
  I, P: Integer;
  Base: String;
  Ok: Boolean;
begin
  Arg := ExpandConstant('{param:URLTEST|}');
  Result := Arg <> '';
  if not Result then
    Exit;
  RequireResultFile('/URLTEST');
  Parts := Arg;
  for I := 0 to 3 do
  begin
    P := Pos('|', Parts);
    if (P = 0) or (I = 3) then
    begin
      F[I] := Parts;
      Parts := '';
    end
    else
    begin
      F[I] := Copy(Parts, 1, P - 1);
      Parts := Copy(Parts, P + 1, MaxInt);
    end;
  end;
  if F[0] = 'default' then
    Ok := UrlAllowedForRelease(F[3], F[1], F[2], '')
  else
    Ok := ParseUpdateUrl(F[0], Base) and UrlAllowedForRelease(F[3], F[1], F[2], Base);
  if Ok then
    SaveStringToFile(ResultFilePath, 'result=ok' + #13#10, False)
  else
    SaveStringToFile(ResultFilePath, 'result=denied' + #13#10, False);
end;

{ Ends the run with Code after recording the outcome in the result file. }
procedure EndRun(Code: Integer; const Reason: String);
begin
  Log('Update check: ' + IntToStr(Code) + ' ' + Reason);
  WriteResult(Code, Reason);
  ExitProcess(Code);
end;

{ Checks /UPDATEURL, which applies to every mode. Sets UpdateBase; ends the run with exit 7 for a value that is not allowed. }
procedure InitUpdateBase;
var
  Url, Base: String;
begin
  UpdateBase := DefaultApiBase;
  UpdateBaseIsOverride := False;
  Url := ExpandConstant('{param:UPDATEURL|}');
  if Url = '' then
    Exit;
  if not ParseUpdateUrl(Url, Base) then
  begin
    if not WizardSilent then
      MsgBox('The update address is not allowed. Only http://127.0.0.1 and http://localhost (port 1-65535) are accepted: ' + Url, mbError, MB_OK);
    EndRun(RefusalCode, 'update url not allowed: ' + Url + ' (only http://127.0.0.1 and http://localhost, with a port from 1 to 65535 when given, are accepted)');
  end;
  UpdateBase := Base;
  UpdateBaseIsOverride := True;
end;

{ Runs the check for /CHECKUPDATE and ends the run (this procedure does not return when the switch is present). }
procedure HandleCheckUpdate;
var
  Cmp: Integer;
  Tag, Current, ExeName, ExeUrl, SumsUrl, Reason, Dir: String;
begin
  if not HasSwitch('/CHECKUPDATE') then
    Exit;
  if not QueryLatestRelease(Cmp, Tag, Current, ExeName, ExeUrl, SumsUrl, Reason) then
  begin
    if not WizardSilent then
      MsgBox('Update check failed: ' + Reason, mbError, MB_OK);
    EndRun(RefusalCode, Reason);
  end;
  if Cmp <> 1 then
  begin
    Reason := 'up to date: the latest release is ' + Tag + ', installed or bundled is ' + Current;
    if Cmp = -2 then
      Reason := 'up to date: release tag ' + Tag + ' is not MAJOR.MINOR.PATCH and is ignored; installed or bundled is ' + Current;
    if not WizardSilent then
      MsgBox('CoCFix ' + Current + ' is up to date.' + #13#10 + Reason, mbInformation, MB_OK);
    EndRun(UpdateExitUpToDate, Reason);
  end;
  Dir := ExpandConstant('{param:DIR|}');
  Reason := DownloadVerifyAndLaunch(Tag, ExeName, ExeUrl, SumsUrl, Dir, WizardSilent);
  if Reason <> '' then
  begin
    if not WizardSilent then
      MsgBox('Update check failed: ' + Reason, mbError, MB_OK);
    EndRun(RefusalCode, Reason);
  end;
  EndRun(UpdateExitLaunched, 'newer release ' + Tag + ' found (installed or bundled ' + Current + '); ' + ExeName + ' was verified and launched');
end;

var
  UpdateButton: TNewButton;

{ "Check for updates" button on the wizard form (visible on the pages before installation): same flow, run through the
  download page (progress, Stop button), outcome shown in a message, newer installer offered. }
procedure CheckUpdateButtonClick(Sender: TObject);
var
  Cmp: Integer;
  Tag, Current, ExeName, ExeUrl, SumsUrl, Reason, Dir: String;
  Found: Boolean;
begin
  { Disabled while a check or download runs, so a second click cannot start another one; restored on every exit path. }
  UpdateButton.Enabled := False;
  try
    UsePage := True;
    UpdatePage.SetText('Checking for a newer CoCFix release...', '');
    UpdatePage.Show;
    try
      Found := QueryLatestRelease(Cmp, Tag, Current, ExeName, ExeUrl, SumsUrl, Reason);
    finally
      UpdatePage.Hide;
      UsePage := False;
    end;
    if not Found then
    begin
      MsgBox('Update check failed. Nothing was installed.' + #13#10 + Reason, mbError, MB_OK);
      Exit;
    end;
    if Cmp <> 1 then
    begin
      MsgBox('CoCFix ' + Current + ' is up to date (latest release: ' + Tag + ').', mbInformation, MB_OK);
      Exit;
    end;
    if MsgBox('CoCFix ' + Tag + ' is available (installed or bundled: ' + Current + ').' + #13#10#13#10 +
      'Download it, verify its SHA-256 hash and run it now? This Setup closes.', mbConfirmation, MB_YESNO) <> IDYES then
      Exit;
    Dir := '';
    if HasGameExe(WizardDirValue) then
      Dir := WizardDirValue;
    UsePage := True;
    UpdatePage.SetText('Downloading CoCFix ' + Tag + '...', '');
    UpdatePage.Show;
    try
      Reason := DownloadVerifyAndLaunch(Tag, ExeName, ExeUrl, SumsUrl, Dir, False);
    finally
      UpdatePage.Hide;
      UsePage := False;
    end;
    if Reason <> '' then
    begin
      MsgBox('The update was not started. Nothing was installed.' + #13#10 + Reason, mbError, MB_OK);
      Exit;
    end;
    ExitProcess(UpdateExitLaunched);
  finally
    UpdateButton.Enabled := True;
  end;
end;

{ Creates the download page and the button, bottom-left on the wizard form level with Cancel and mirroring its margin. }
procedure InitUpdateUi;
begin
  UpdatePage := CreateDownloadPage('Check for updates', 'Contacting the CoCFix release server.', nil);
  UpdateButton := TNewButton.Create(WizardForm);
  UpdateButton.Parent := WizardForm;
  UpdateButton.Caption := 'Check for updates';
  UpdateButton.Width := WizardForm.CalculateButtonWidth([UpdateButton.Caption]);
  UpdateButton.Height := WizardForm.CancelButton.Height;
  UpdateButton.Left := WizardForm.ClientWidth - (WizardForm.CancelButton.Left + WizardForm.CancelButton.Width);
  UpdateButton.Top := WizardForm.CancelButton.Top;
  UpdateButton.Anchors := [akLeft, akBottom];
  UpdateButton.OnClick := @CheckUpdateButtonClick;
end;

{ Called from CurPageChanged: the button belongs to the pages before installation only. }
procedure UpdateButtonForPage(CurPageID: Integer);
begin
  UpdateButton.Visible := (CurPageID = wpWelcome) or (CurPageID = wpLicense) or (CurPageID = wpSelectDir);
end;
