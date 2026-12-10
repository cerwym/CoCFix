{ Strict MAJOR.MINOR.PATCH version comparison and the test-aid plumbing around it. Included from cocfix.iss inside [Code].
  Test aids, honoured in every mode: /RESULTFILE=<file> names the file that test switches write their output to,
  /VERSIONTEST="a|b" writes result=<n> (CompareCoCFixVersions(a, b)) to it and exits 0 before anything is installed.
  A test switch without /RESULTFILE= has nowhere to write: the run logs that and exits with TestAidUsageExit instead of reporting success.
  An empty /VERSIONTEST= is treated as absent. }

const
  TestAidUsageExit = 9;

{ File named by /RESULTFILE=, or '' when the switch is absent. }
function ResultFilePath: String;
begin
  Result := ExpandConstant('{param:RESULTFILE|}');
end;

{ One version part: 1 to 9 digits, nothing else. Returns the value, or -1 when the part is invalid. }
function VersionPartValue(const S: String): Integer;
var
  I: Integer;
begin
  Result := -1;
  if (Length(S) < 1) or (Length(S) > 9) then
    Exit;
  for I := 1 to Length(S) do
    if (S[I] < '0') or (S[I] > '9') then
      Exit;
  Result := StrToIntDef(S, -1);
end;

{ Ends the run with TestAidUsageExit when a test switch was given without /RESULTFILE=. }
procedure RequireResultFile(const Switch: String);
begin
  if ResultFilePath = '' then
  begin
    Log(Switch + ' needs /RESULTFILE=<file>');
    ExitProcess(TestAidUsageExit);
  end;
end;

{ Splits "X.Y.Z" (one leading "v" allowed) into three numbers. False for anything else:
  a suffix such as "-beta", fewer or more than three parts, empty parts, non-digits, parts over 9 digits. }
function ParseCoCFixVersion(const Text: String; var Parts: array of Integer): Boolean;
var
  S: String;
  P, I: Integer;
begin
  Result := False;
  S := Text;
  if (Length(S) > 0) and (S[1] = 'v') then
    Delete(S, 1, 1);
  for I := 0 to 2 do
  begin
    P := Pos('.', S);
    if I < 2 then
    begin
      if P = 0 then
        Exit;
      Parts[I] := VersionPartValue(Copy(S, 1, P - 1));
      Delete(S, 1, P);
    end
    else
    begin
      if P <> 0 then
        Exit;
      Parts[I] := VersionPartValue(S);
    end;
    if Parts[I] < 0 then
      Exit;
  end;
  Result := True;
end;

{ -1 when A < B, 0 when equal, 1 when A > B, -2 when either side is not MAJOR.MINOR.PATCH. }
function CompareCoCFixVersions(A, B: String): Integer;
var
  PA, PB: array of Integer;
  I: Integer;
begin
  Result := -2;
  SetArrayLength(PA, 3);
  SetArrayLength(PB, 3);
  if not ParseCoCFixVersion(A, PA) then
    Exit;
  if not ParseCoCFixVersion(B, PB) then
    Exit;
  Result := 0;
  for I := 0 to 2 do
    if PA[I] <> PB[I] then
    begin
      if PA[I] < PB[I] then
        Result := -1
      else
        Result := 1;
      Exit;
    end;
end;

{ Handles /VERSIONTEST="a|b". Returns True when the switch was present (the caller then exits). }
function HandleVersionTest: Boolean;
var
  Arg: String;
  P: Integer;
begin
  Arg := ExpandConstant('{param:VERSIONTEST|}');
  Result := Arg <> '';
  if not Result then
    Exit;
  RequireResultFile('/VERSIONTEST');
  P := Pos('|', Arg);
  if P = 0 then
    P := Length(Arg) + 1;
  SaveStringToFile(ResultFilePath, 'result=' + IntToStr(CompareCoCFixVersions(Copy(Arg, 1, P - 1), Copy(Arg, P + 1, MaxInt))) + #13#10, False);
end;
