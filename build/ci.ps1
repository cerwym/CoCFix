# The whole CI pipeline in one script: build, run the unit tests, package into out\dist, build and test the installer.
# GitHub Actions calls this script (ci.yml: all stages; release.yml: one stage per job so code signing can sit between them),
# so a local run is the same as CI.
#   .\build\ci.ps1                                   all stages in order (zip, setup exe, SHA256SUMS.txt in out\dist)
#   .\build\ci.ps1 -SkipBuild                        all stages, but package the existing out\build (quick packaging test)
#   .\build\ci.ps1 -Stage Build                      build the DLL and run the unit tests; leaves out\build\dinput8.dll
#   .\build\ci.ps1 -Stage Package -DllPath <file>    zip and setup exe built around that DLL (default out\build\dinput8.dll),
#                                                    then the installer tests run against the same DLL
#   .\build\ci.ps1 -Stage Hash                       SHA256SUMS.txt over the zip and setup exe now in out\dist (a code-signed
#                                                    setup exe placed there is hashed as it is)
param(
    [ValidateSet('All', 'Build', 'Package', 'Hash')][string]$Stage = 'All',
    [string]$DllPath = '',
    [switch]$SkipBuild
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$ver = [regex]::Match((Get-Content (Join-Path $root 'src\platform\common.h') -Raw), 'COCFIX_VERSION "([^"]+)"').Groups[1].Value
if (-not $ver) { throw 'COCFIX_VERSION not found in src\platform\common.h' }
# A release tag must match the source version, or the assets would carry another version than the tag.
if ($env:GITHUB_REF_TYPE -eq 'tag' -and $env:GITHUB_REF_NAME -ne "v$ver") { throw "tag '$($env:GITHUB_REF_NAME)' does not match COCFIX_VERSION v$ver" }
if ($DllPath -and $Stage -notin 'All', 'Package') { throw "-DllPath applies to the Package stage only (stage is $Stage)" }

$builtDll = Join-Path $root 'out\build\dinput8.dll'
$dist = Join-Path $root 'out\dist'
$zip = Join-Path $dist "CoCFix-$ver.zip"
$setup = "CoCFix-$ver-setup.exe"

if ($Stage -in 'All', 'Build') {
    if (-not $SkipBuild) { & (Join-Path $PSScriptRoot 'build.ps1') -NoDeploy -Test }
    if (-not (Test-Path $builtDll)) { throw "missing $builtDll" }
}

if ($Stage -in 'All', 'Package') {
    $dll = if ($DllPath) { $DllPath } else { $builtDll }
    if (-not (Test-Path $dll)) { throw "missing $dll" }
    $dll = (Resolve-Path -LiteralPath $dll).Path

    $stageDir = Join-Path $dist "CoCFix-$ver"
    Remove-Item $dist -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force (Join-Path $stageDir 'Engine') | Out-Null
    Copy-Item $dll (Join-Path $stageDir 'Engine\dinput8.dll')
    Copy-Item (Join-Path $root 'README.md') $stageDir
    Copy-Item (Join-Path $root 'LICENSE') $stageDir
    Copy-Item (Join-Path $root 'docs\SETTINGS.md') $stageDir
    Compress-Archive -Path (Join-Path $stageDir '*') -DestinationPath $zip
    Write-Host "Packaged $zip"

    # The installer, then its tests (run against the same DLL). The tests build their own installers (other versions too)
    # into out\dist, so afterwards everything but this version's setup exe is removed.
    & (Join-Path $PSScriptRoot 'installer.ps1') -DllPath $dll | Out-Host
    if (-not (Test-Path (Join-Path $dist $setup))) { throw "missing $setup in $dist" }
    & (Join-Path $root 'tests\installer\run_all.ps1') -DllPath $dll
    if ($LASTEXITCODE -ne 0) { throw 'installer tests failed' }
    Get-ChildItem $dist -Filter '*-setup.exe' | Where-Object Name -ne $setup | Remove-Item -Force
    if (-not (Test-Path (Join-Path $dist $setup))) { throw "missing $setup in $dist after the installer tests" }
}

if ($Stage -in 'All', 'Hash') {
    foreach ($need in @($zip, (Join-Path $dist $setup))) { if (-not (Test-Path $need)) { throw "missing $need (run the Package stage first)" } }
    # SHA256SUMS.txt: "<lowercase sha256>  <file name>" per artifact (two spaces). The installer's update check (SumsHashFor in
    # installer\update.iss) reads exactly this shape, so the file is parsed back the same way before it is accepted.
    $artifacts = @($zip, (Join-Path $dist $setup))
    $lines = foreach ($a in $artifacts) { "$((Get-FileHash $a -Algorithm SHA256).Hash.ToLower())  $(Split-Path $a -Leaf)" }
    $sums = Join-Path $dist 'SHA256SUMS.txt'
    $lines | Set-Content $sums -Encoding ascii
    foreach ($a in $artifacts) {
        $name = Split-Path $a -Leaf
        $want = (Get-FileHash $a -Algorithm SHA256).Hash.ToLower()
        $got = $null
        foreach ($l in (Get-Content $sums)) {
            $t = $l.Trim()
            if ($t.Length -lt 66) { continue }
            $h = $t.Substring(0, 64).ToLower()
            if ($h -notmatch '^[0-9a-f]{64}$') { continue }
            $n = $t.Substring(64).Trim().TrimStart('*')
            if ($t[64] -eq ' ' -and $n -eq $name) { $got = $h; break }
        }
        if ($got -ne $want) { throw "SHA256SUMS.txt does not give the installer's parser the hash of $name" }
    }
    Get-Content $sums | ForEach-Object { Write-Host "SHA256 $_" }
}
