; CoCFix installer. Compiled by build\installer.ps1, which passes:
;   /DAppVersion=X.Y.Z  /DDllPath=<path to dinput8.dll>  (and /O /F for the output name)
#ifndef AppVersion
  #error AppVersion is not defined (compile through build\installer.ps1)
#endif
#ifndef DllPath
  #error DllPath is not defined (compile through build\installer.ps1)
#endif
#define RepoRoot SourcePath + ".."
; Single source of the product GUID (AppId here, the uninstall key in update.iss).
#define AppGuid "B6E4C1D2-5A7F-4E0B-9C3D-2F8A61D4E7B9"

[Setup]
AppId={{{#AppGuid}}
AppName=CoCFix
AppVersion={#AppVersion}
AppPublisher=CoCFix
AppPublisherURL=https://github.com/Cerwym/CoCFix
AppSupportURL=https://github.com/Cerwym/CoCFix/issues
AppUpdatesURL=https://github.com/Cerwym/CoCFix/releases
VersionInfoVersion={#AppVersion}.0
VersionInfoProductName=CoCFix
VersionInfoProductVersion={#AppVersion}.0
VersionInfoProductTextVersion={#AppVersion}
VersionInfoCompany=CoCFix
VersionInfoDescription=CoCFix installer
DefaultDirName={code:DefaultInstallDir}
DisableDirPage=no
; DefaultDirName is a code function: without this, Browse would append its last path part to the chosen folder.
AppendDefaultDirName=no
; The Engine folder always exists.
DirExistsWarning=no
DisableProgramGroupPage=yes
DisableReadyPage=yes
Uninstallable=yes
UninstallDisplayName=CoCFix
UninstallFilesDir={app}\CoCFix
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=commandline dialog
ArchitecturesInstallIn64BitMode=
OutputBaseFilename=CoCFix-{#AppVersion}-setup
LicenseFile={#RepoRoot}\LICENSE
WizardStyle=modern
Compression=lzma2
SolidCompression=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Files]
; cocfix.ini holds the player's settings: written only when absent and kept by a silent uninstall (an interactive uninstall asks whether to delete it).
; The DLL fills in every missing key with its default, so the shipped file is a stub.
Source: "cocfix.ini"; DestDir: "{app}"; Flags: onlyifdoesntexist uninsneveruninstall
Source: "{#RepoRoot}\README.md"; DestDir: "{app}\CoCFix"; Flags: ignoreversion
Source: "{#RepoRoot}\LICENSE"; DestDir: "{app}\CoCFix"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "{#RepoRoot}\docs\SETTINGS.md"; DestDir: "{app}\CoCFix"; Flags: ignoreversion
; The DLL is installed last: a failure while copying the other files leaves the player's existing dinput8.dll in place.
Source: "{#DllPath}"; DestDir: "{app}"; DestName: "dinput8.dll"; Flags: ignoreversion

[Dirs]
; PrepareToInstall may create this folder (backup marker) before Setup does; always remove it on uninstall when empty.
Name: "{app}\CoCFix"; Flags: uninsalwaysuninstall

[UninstallDelete]
Type: files; Name: "{app}\CoCFix\bak.sha256"

[Code]
{ Ends the process at once with the given exit code (InitializeSetup cannot choose one).
  Limitation: Setup's temporary extraction folder is not cleaned up when this is used. }
procedure ExitProcess(ExitCode: Integer); external 'ExitProcess@kernel32.dll stdcall';

#include "detect.iss"
#include "version.iss"
#include "guards.iss"
#include "update.iss"

var
  EditionLabel: TNewStaticText;

{ Detected Engine folder, or a placeholder when nothing was found. The placeholder never contains the game exe, so
  PrepareToInstall refuses it (exit 7); an empty DefaultDirName would make Setup fail earlier with another code. }
function DefaultInstallDir(Param: String): String;
begin
  Result := GameEngineDir('');
  if Result = '' then
    Result := ExpandConstant('{localappdata}\CoCFix-game-not-found');
end;

function InitializeSetup: Boolean;
var
  ResultFile: String;
begin
  Result := True;
  { A stale /RESULTFILE= from an earlier run must never be read as this run's outcome. }
  if ResultFilePath <> '' then
    SaveStringToFile(ResultFilePath, '', False);
  ResultFile := ExpandConstant('{param:DETECTRESULT|}');
  if ResultFile <> '' then
  begin
    SaveStringToFile(ResultFile, 'edition=' + DetectedEditionName + #13#10 + 'dir=' + GameEngineDir('') + #13#10, False);
    ExitProcess(0);
  end;
  if HandleVersionTest then
    ExitProcess(0);
  if HandleUrlTest then
    ExitProcess(0);
  InitUpdateBase;
  HandleCheckUpdate;
end;

procedure InitializeWizard;
begin
  EditionLabel := TNewStaticText.Create(WizardForm);
  EditionLabel.Parent := WizardForm.SelectDirPage;
  EditionLabel.Left := WizardForm.DirEdit.Left;
  EditionLabel.Top := WizardForm.DirEdit.Top + WizardForm.DirEdit.Height + ScaleY(8);
  EditionLabel.AutoSize := False;
  EditionLabel.WordWrap := True;
  EditionLabel.Width := WizardForm.DirEdit.Width;
  EditionLabel.Height := ScaleY(32);
  if DetectedEditionName = 'none' then
    EditionLabel.Caption := 'No Steam or GOG install was found. Select the game''s Engine folder (the one containing ' + GameExe + ').'
  else
    EditionLabel.Caption := 'Detected ' + DetectedEditionName + ' edition.';
  InitUpdateUi;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
    InstallReachedPostInstall := True
  else if CurStep = ssDone then
    WriteResult(0, 'installed');
end;

procedure DeinitializeSetup;
begin
  CleanupBackupIfAborted;
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  UpdateButtonForPage(CurPageID);
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  { Silent runs skip the prompt; PrepareToInstall refuses an invalid folder with exit 7. }
  if (CurPageID = wpSelectDir) and not WizardSilent then
    if not HasGameExe(WizardDirValue) then
    begin
      MsgBox('The selected folder does not contain ' + GameExe + '. Select the game''s Engine folder.', mbError, MB_OK);
      Result := False;
    end;
end;
