# Build script behaviour that needs no installer run: the message when Inno Setup and Chocolatey are both missing, and the
# argument checks of installer.ps1 and ci.ps1.
#   pwsh tests\installer\test_buildscripts.ps1 [-NoBuild]
param([switch]$NoBuild)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
$pwsh = (Get-Command pwsh).Source
$installer = Join-Path $script:Root 'build\installer.ps1'
$ci = Join-Path $script:Root 'build\ci.ps1'
$scratch = Join-Path $env:TEMP ("cocfix-bs-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Force $scratch | Out-Null
try {
    # No ISCC.exe anywhere (empty PATH, the Inno Setup folders redirected to an empty folder) and no choco on the PATH.
    $cmd = "`$env:PATH=''; `$env:LOCALAPPDATA='$scratch'; `$env:ProgramFiles='$scratch'; `${env:ProgramFiles(x86)}='$scratch'; `$env:COCFIX_DLL=''; & '$installer' -NoBuild"
    $out = & $pwsh -NoProfile -Command $cmd 2>&1 | Out-String
    Assert-True ($LASTEXITCODE -ne 0) 'installer.ps1 fails when ISCC.exe and choco are missing'
    Assert-True ($out -match 'ISCC\.exe not found and Chocolatey \(choco\) is not available') "the message names the missing ISCC and choco (got '$($out.Trim())')"

    $out = & $pwsh -NoProfile -Command "`$env:COCFIX_DLL=''; & '$installer' -DllPath '$scratch\nothing.dll'" 2>&1 | Out-String
    Assert-True ($LASTEXITCODE -ne 0 -and $out -match 'missing .*nothing\.dll') "installer.ps1 -DllPath with a missing file fails (got '$($out.Trim())')"

    $out = & $pwsh -NoProfile -Command "& '$ci' -Stage Build -DllPath '$scratch\x.dll'" 2>&1 | Out-String
    Assert-True ($LASTEXITCODE -ne 0 -and $out -match '-DllPath applies to the Package stage only') 'ci.ps1 -Stage Build -DllPath is rejected'

    $out = & $pwsh -NoProfile -Command "& '$ci' -Stage Nope" 2>&1 | Out-String
    Assert-True ($LASTEXITCODE -ne 0) 'ci.ps1 rejects an unknown stage'
} finally {
    Remove-Item $scratch -Recurse -Force -ErrorAction SilentlyContinue
}
if ($script:Failures) { Write-Host "$($script:Failures) failure(s)"; exit 1 }
Write-Host 'PASS'
