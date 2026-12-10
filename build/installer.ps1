# Builds the Inno Setup installer into out\dist and prints its path.
#   .\build\installer.ps1                     build the DLL, then the installer
#   .\build\installer.ps1 -NoBuild            use the existing out\build\dinput8.dll
#   .\build\installer.ps1 -DllPath <file>     package this DLL (for example the code-signed one); nothing is built
#   .\build\installer.ps1 -Version 0.8.0      pass another version to Inno (installer tests only; the DLL keeps its own)
param([switch]$NoBuild, [string]$Version = '', [string]$DllPath = '')
$ErrorActionPreference = 'Stop'
# The installer tests (tests\installer\run_all.ps1 -DllPath) hand the DLL under test to every installer.ps1 call through COCFIX_DLL.
if (-not $DllPath -and $env:COCFIX_DLL) { $DllPath = $env:COCFIX_DLL }
$root = Split-Path $PSScriptRoot -Parent
$ver = [regex]::Match((Get-Content (Join-Path $root 'src\platform\common.h') -Raw), 'COCFIX_VERSION "([^"]+)"').Groups[1].Value
if (-not $ver) { throw 'COCFIX_VERSION not found in src\platform\common.h' }
if ($ver -notmatch '^\d+\.\d+\.\d+$') { throw "COCFIX_VERSION '$ver' is not MAJOR.MINOR.PATCH" }
if ($Version) {
    if ($Version -notmatch '^\d+\.\d+\.\d+$') { throw "-Version '$Version' is not MAJOR.MINOR.PATCH" }
    $ver = $Version
}

function Find-Iscc {
    $c = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($c) { return $c.Source }
    $dirs = @(
        (Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6'),
        (Join-Path $env:ProgramFiles 'Inno Setup 6'),
        (Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6'))
    foreach ($d in $dirs) { $p = Join-Path $d 'ISCC.exe'; if (Test-Path $p) { return $p } }
    return $null
}
$iscc = Find-Iscc
if (-not $iscc) {
    if (-not (Get-Command choco -ErrorAction SilentlyContinue)) {
        throw 'ISCC.exe not found and Chocolatey (choco) is not available. Install Inno Setup 6.7.3 (https://jrsoftware.org/isdl.php) or Chocolatey, then run again.'
    }
    Write-Host 'Inno Setup not found; installing with Chocolatey'
    choco install innosetup --version 6.7.3 -y --no-progress | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "choco install innosetup failed ($LASTEXITCODE)" }
    $iscc = Find-Iscc
}
if (-not $iscc) { throw 'ISCC.exe not found (install Inno Setup 6)' }

if ($DllPath) {
    $dll = (Resolve-Path -LiteralPath $DllPath -ErrorAction SilentlyContinue).Path
    if (-not $dll) { throw "missing $DllPath" }
} else {
    if (-not $NoBuild) { & (Join-Path $PSScriptRoot 'build.ps1') -NoDeploy | Out-Host }
    $dll = Join-Path $root 'out\build\dinput8.dll'
}
if (-not (Test-Path $dll)) { throw "missing $dll" }

$dist = Join-Path $root 'out\dist'
New-Item -ItemType Directory -Force $dist | Out-Null
& $iscc "/DAppVersion=$ver" "/DDllPath=$dll" "/O$dist" "/FCoCFix-$ver-setup" (Join-Path $root 'installer\cocfix.iss') | Out-Host
if ($LASTEXITCODE -ne 0) { throw "ISCC failed ($LASTEXITCODE)" }
$exe = Join-Path $dist "CoCFix-$ver-setup.exe"
if (-not (Test-Path $exe)) { throw "missing $exe" }
$exe
