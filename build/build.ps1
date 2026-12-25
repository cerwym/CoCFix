# Builds CoCFix (32-bit dinput8.dll) into out\build and optionally copies it into <GameDir>\Engine.
#   .\build\build.ps1                    build and deploy
#   .\build\build.ps1 -NoDeploy          build only
#   .\build\build.ps1 -NoDeploy -Test    build, then run the unit tests (optional -Filter <name part>)
# Game folder (deploy and game-dependent tests): -GameDir, else $env:COC_GAME_DIR, else the default Steam install.
param([switch]$NoDeploy, [switch]$Test, [string]$Filter = '', [string]$GameDir = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$out = Join-Path $root 'out\build'
if (-not $GameDir) { $GameDir = $env:COC_GAME_DIR }
if (-not $GameDir -and -not $NoDeploy) { $GameDir = 'C:\Program Files (x86)\Steam\steamapps\common\Call of Cthulhu' }
if (-not $NoDeploy -and -not (Test-Path (Join-Path $GameDir 'Engine'))) { throw "Game folder not found: $GameDir (pass -GameDir or set COC_GAME_DIR)" }
if ($GameDir) { $env:COC_GAME_DIR = $GameDir }
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Visual Studio C++ tools not found' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvarsall.bat'
$cmd = "`"$vcvars`" x86 >nul && cd /d `"$root`" && cmake -S . -B out/build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build out/build"
cmd /c $cmd
if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
if ($Test) {
    & (Join-Path $out 'cocfix_tests.exe') $Filter
    if ($LASTEXITCODE -ne 0) { throw 'unit tests failed' }
}
if (-not $NoDeploy) {
    Copy-Item (Join-Path $out 'dinput8.dll') (Join-Path $GameDir 'Engine\dinput8.dll') -Force
    Copy-Item (Join-Path $out 'SDL3.dll') (Join-Path $GameDir 'Engine\SDL3.dll') -Force
    Write-Host "Deployed to $GameDir\Engine\dinput8.dll"
}
