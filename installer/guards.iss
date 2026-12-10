{ Install-time guards (foreign DLL, downgrade, locked DLL, backup) and uninstall behaviour. Included from cocfix.iss inside [Code].
  Refusals are returned from PrepareToInstall (Setup then exits with code 7) and, when /RESULTFILE= is given, written to it as
  "7 <reason>". /FORCEREPLACE lets a silent run replace a foreign dinput8.dll after saving it as dinput8.dll.bak. }

const
  RefusalCode = 7;
  ProductNameCoCFix = 'CoCFix';
  { Files larger than this are classified as foreign without being read (a CoCFix DLL is far smaller). }
  MaxProductNameScanBytes = 67108864;

var
  { Set when this run created the backup files, so an aborted run can remove them again. }
  BakCreatedThisRun, MarkerCreatedThisRun, InstallReachedPostInstall: Boolean;

type
  TDllOwner = (doAbsent, doOwn, doOwnNewer, doForeign);

{ Writes "<code> <reason>" to the /RESULTFILE= file (replacing its content), when one was given. }
procedure WriteResult(Code: Integer; const Reason: String);
begin
  if ResultFilePath <> '' then
    SaveStringToFile(ResultFilePath, IntToStr(Code) + ' ' + Reason + #13#10, False);
end;

function HasSwitch(const Name: String): Boolean;
var
  I: Integer;
begin
  Result := False;
  for I := 1 to ParamCount do
    if CompareText(ParamStr(I), Name) = 0 then
    begin
      Result := True;
      Exit;
    end;
end;

{ The text as UTF-16LE bytes (one byte per character in the result) followed by the two-byte terminator. }
function Utf16Bytes(const S: String): String;
var
  I: Integer;
begin
  Result := '';
  for I := 1 to Length(S) do
    Result := Result + S[I] + #0;
  Result := Result + #0#0;
end;

{ True when the file's VERSIONINFO resource has ProductName = CoCFix. The resource stores the key and the value as
  UTF-16 strings with the value 4-byte aligned after the key, so the bytes are searched directly (Pascal Script has no
  call that returns a string field of the version resource). }
function HasCoCFixProductName(const FileName: String): Boolean;
var
  Raw: AnsiString;
  Data, Tail: String;
  P, Q, I: Integer;
  Size: Int64;
begin
  Result := False;
  Size := 0;
  if not FileSize64(FileName, Size) then
    Exit;
  if Size > MaxProductNameScanBytes then
  begin
    Log('Not read for the ProductName check (over 64 MB): ' + FileName);
    Exit;
  end;
  if not LoadStringFromFile(FileName, Raw) then
    Exit;
  Data := Raw;
  P := Pos(Utf16Bytes('ProductName'), Data);
  if P = 0 then
    Exit;
  Tail := Copy(Data, P + Length(Utf16Bytes('ProductName')), 24);
  Q := Pos(Utf16Bytes(ProductNameCoCFix), Tail);
  if (Q < 1) or (Q > 3) then
    Exit;
  for I := 1 to Q - 1 do
    if Tail[I] <> #0 then
      Exit;
  Result := True;
end;

{ File version without the fourth component ("0.9.0.0" gives "0.9.0"); '' when the file has no version resource. }
function FileVersionTriple(const FileName: String): String;
var
  V: String;
  I: Integer;
begin
  Result := '';
  if not GetVersionNumbersString(FileName, V) then
    Exit;
  { GetVersionNumbersString always yields four components; drop the last one. }
  I := Length(V);
  while (I > 0) and (V[I] <> '.') do
    I := I - 1;
  if I > 0 then
    Result := Copy(V, 1, I - 1);
end;

function ClassifyDll(const DllPath: String): TDllOwner;
var
  Installed: String;
begin
  if not FileExists(DllPath) then
  begin
    Result := doAbsent;
    Exit;
  end;
  Result := doForeign;
  if not HasCoCFixProductName(DllPath) then
    Exit;
  Installed := FileVersionTriple(DllPath);
  if CompareCoCFixVersions(Installed, '{#AppVersion}') = -2 then
    Exit;
  if CompareCoCFixVersions(Installed, '{#AppVersion}') > 0 then
    Result := doOwnNewer
  else
    Result := doOwn;
end;

{ True when the file cannot be opened for exclusive read/write: normally the game has dinput8.dll loaded or another process holds it;
  a read-only file or missing permission gives the same result (Pascal Script cannot tell them apart). }
function IsFileLocked(const FileName: String): Boolean;
var
  S: TFileStream;
begin
  Result := False;
  try
    S := TFileStream.Create(FileName, fmOpenReadWrite or fmShareExclusive);
    S.Free;
  except
    Result := True;
  end;
end;

{ Logs the refusal, records it in the result file and returns the text for PrepareToInstall. }
function Refuse(const Reason: String): String;
begin
  Log('Refused: ' + Reason);
  WriteResult(RefusalCode, Reason);
  Result := Reason;
end;

{ File under Engine\CoCFix\ holding the SHA-256 of the .bak this installer created; uninstall restores a .bak only when it matches. }
function BackupMarkerPath(const EngineDir: String): String;
begin
  Result := AddBackslash(EngineDir) + 'CoCFix\bak.sha256';
end;

{ Saves the foreign DLL as dinput8.dll.bak. Returns '' on success or the refusal reason.
  Rule: an existing .bak with identical content is reused; a different one is never overwritten. }
function BackupForeignDll(const DllPath: String): String;
var
  Bak: String;
begin
  Result := '';
  Bak := DllPath + '.bak';
  if FileExists(Bak) then
  begin
    if GetSHA256OfFile(Bak) <> GetSHA256OfFile(DllPath) then
      Result := 'An existing dinput8.dll.bak differs from the dinput8.dll in the way. Move or delete the .bak and run Setup again: ' + Bak;
  end
  else if not CopyFile(DllPath, Bak, True) then
    Result := 'Could not save a backup of the existing dinput8.dll as ' + Bak
  else
    BakCreatedThisRun := True;
  if Result = '' then
  begin
    ForceDirectories(ExtractFilePath(BackupMarkerPath(ExtractFilePath(DllPath))));
    if not FileExists(BackupMarkerPath(ExtractFilePath(DllPath))) then
      MarkerCreatedThisRun := True;
    if not SaveStringToFile(BackupMarkerPath(ExtractFilePath(DllPath)), GetSHA256OfFile(Bak), False) then
      Result := 'Could not record the backup of dinput8.dll';
  end;
end;

{ True when a file can be created (and deleted) in the folder. }
function CanWriteDir(const Dir: String): Boolean;
var
  Probe: String;
begin
  Probe := AddBackslash(Dir) + 'cocfix-write-test.tmp';
  Result := SaveStringToFile(Probe, 'x', False);
  if Result and not DeleteFile(Probe) then
    Log('Could not delete the write-test file ' + Probe + '; it can be removed by hand.');
end;

{ Called from DeinitializeSetup. When this run saved a backup but never reached the install step, the backup files it
  created are removed again; a .bak is deleted only while dinput8.dll is still the file it was copied from (once the
  DLL was replaced, the .bak is the only copy of the original). A pre-existing .bak is never touched; the marker is removed together with a .bak this run created. }
procedure CleanupBackupIfAborted;
var
  Dir, Dll, Bak: String;
begin
  if InstallReachedPostInstall or not (BakCreatedThisRun or MarkerCreatedThisRun) then
    Exit;
  Dir := AddBackslash(WizardDirValue);
  Dll := Dir + 'dinput8.dll';
  Bak := Dll + '.bak';
  if BakCreatedThisRun and FileExists(Bak) then
  begin
    if SameText(GetSHA256OfFile(Bak), GetSHA256OfFile(Dll)) then
    begin
      DeleteFile(Bak);
      { The marker names the .bak just deleted, whether this run created it or overwrote an older one. }
      DeleteFile(BackupMarkerPath(Dir));
    end
    else
      Log('Setup did not finish; keeping ' + Bak + ' because dinput8.dll was already replaced.');
  end
  else if MarkerCreatedThisRun then
    DeleteFile(BackupMarkerPath(Dir));
  RemoveDir(Dir + 'CoCFix');
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Dll: String;
begin
  Result := '';
  if not HasGameExe(WizardDirValue) then
  begin
    Result := Refuse('game not found: ' + WizardDirValue + ' does not contain ' + GameExe + '. Pass /DIR= with the game''s Engine folder.');
    Exit;
  end;
  if not CanWriteDir(WizardDirValue) then
  begin
    if IsAdminInstallMode then
      Result := Refuse('no write access: ' + WizardDirValue + ' cannot be written to, even with administrator rights.')
    else
      Result := Refuse('no write access: ' + WizardDirValue + ' cannot be written to (run Setup again and choose "Install for all users", or pass /ALLUSERS).');
    Exit;
  end;
  Dll := AddBackslash(WizardDirValue) + 'dinput8.dll';
  if not FileExists(Dll) then
    Exit;
  { Locked first: a held file cannot be read for classification either. }
  if IsFileLocked(Dll) then
  begin
    Result := Refuse('locked: ' + Dll + ' cannot be opened for writing (is the game running?). Close Call of Cthulhu and run Setup again.');
    Exit;
  end;
  case ClassifyDll(Dll) of
    doOwnNewer:
      if WizardSilent then
      begin
        Result := Refuse('downgrade: a newer CoCFix (' + FileVersionTriple(Dll) + ') is installed; this Setup is {#AppVersion}.');
        Exit;
      end
      else if SuppressibleMsgBox('A newer CoCFix (' + FileVersionTriple(Dll) + ') is already installed. Install the older {#AppVersion} over it?',
        mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDNO) <> IDYES then
      begin
        Result := Refuse('downgrade: declined to replace CoCFix ' + FileVersionTriple(Dll) + ' with {#AppVersion}.');
        Exit;
      end;
    doForeign:
      begin
        if WizardSilent then
        begin
          if not HasSwitch('/FORCEREPLACE') then
          begin
            Result := Refuse('foreign: ' + Dll + ' is not a CoCFix build. Pass /FORCEREPLACE to replace it (it is saved as dinput8.dll.bak).');
            Exit;
          end;
        end
        else if SuppressibleMsgBox('The folder already contains a dinput8.dll that is not a CoCFix build. Replace it? It is saved as dinput8.dll.bak and restored on uninstall.',
          mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDNO) <> IDYES then
        begin
          Result := Refuse('foreign: declined to replace ' + Dll + '.');
          Exit;
        end;
        Result := BackupForeignDll(Dll);
        if Result <> '' then
          Result := Refuse('backup: ' + Result);
      end;
  end;
end;

var
  RestoreBackup: Boolean;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Dir, Dll, Bak: String;
  Raw: AnsiString;
begin
  Dir := AddBackslash(ExpandConstant('{app}'));
  Dll := Dir + 'dinput8.dll';
  Bak := Dll + '.bak';
  if CurUninstallStep = usUninstall then
  begin
    { Decided before the marker is deleted: restore only a .bak this installer created (the marker holds its hash). }
    RestoreBackup := FileExists(Bak) and LoadStringFromFile(BackupMarkerPath(Dir), Raw) and
      SameText(Trim(String(Raw)), GetSHA256OfFile(Bak));
    if FileExists(Bak) and not RestoreBackup then
      Log('Leaving ' + Bak + ': it was not created by this installer.');
  end;
  if CurUninstallStep <> usPostUninstall then
    Exit;
  if RestoreBackup then
  begin
    DeleteFile(Dll);
    if not RenameFile(Bak, Dll) then
      Log('Could not restore ' + Bak);
  end;
  if (not UninstallSilent) and (FileExists(Dir + 'cocfix.ini') or DirExists(Dir + 'cocfix_lighting')) then
    if MsgBox('Also delete your CoCFix settings (cocfix.ini) and lighting profiles (cocfix_lighting)?', mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
    begin
      DeleteFile(Dir + 'cocfix.ini');
      DelTree(Dir + 'cocfix_lighting', True, True, True);
    end;
end;
