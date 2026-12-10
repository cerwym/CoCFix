; Stand-in for a newer CoCFix setup exe in the update-check tests. Compiled by test_update.ps1 with
;   /DMarkerFile=<file>
; It installs nothing: when run it writes its command line to the marker file and quits.
[Setup]
AppName=CoCFix update test stub
AppVersion=0.0.0
DefaultDirName={tmp}\cocfix-stub
CreateAppDir=no
Uninstallable=no
PrivilegesRequired=lowest

[Code]
function InitializeSetup: Boolean;
begin
  SaveStringToFile('{#MarkerFile}', GetCmdTail, False);
  Result := False;
end;
