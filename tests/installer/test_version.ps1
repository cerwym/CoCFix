# Version comparison tests: runs the installer with /VERSIONTEST="a|b" and reads the result file.
# Nothing is installed (the switch exits before any wizard page or install).
#   pwsh tests\installer\test_version.ps1 [-NoBuild]
param([switch]$NoBuild)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')

$script = Join-Path $script:Root 'build\installer.ps1'
$exe = if ($NoBuild) { & $script -NoBuild } else { & $script }
$exe = @($exe)[-1]
Assert-True (Test-Path $exe) "installer built: $exe"

$decoy = Join-Path $env:TEMP ("cocfix-ver-" + [guid]::NewGuid().ToString('N').Substring(0, 8))

function Get-Compare {
    param([string]$Pair)
    $out = Get-ResultFile 'version.txt'
    $rc = Invoke-Setup -Exe $exe -Args @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/DIR=`"$decoy`"", "/VERSIONTEST=`"$Pair`"", "/RESULTFILE=`"$out`"")
    $value = $null
    if (Test-Path $out) {
        foreach ($line in Get-Content $out) { if ($line -match '^result=(-?\d+)$') { $value = [int]$Matches[1] } }
    }
    @{ rc = $rc; value = $value }
}

$cases = @(
    @('0.9.0|0.9.1', -1),
    @('0.10.0|0.9.9', 1),
    @('1.0.0|1.0.0', 0),
    @('0.9.0-beta|0.9.0', -2),
    @('v0.9.0|0.9.0', 0),
    @('0.9|0.9.0', -2),
    @('|', -2),
    @('1.0.0|0.99.99', 1),
    @('0.9.0|v0.9.0', 0),
    @('0.9.0|0.9.0.0', -2),
    @('1.2.3|1.2.x', -2),
    @('1.2.3|1.2.123456789012', -2),
    @('1.2.3|', -2),
    @('vv1.2.3|1.2.3', -2),
    @('1.2.3|1..3', -2),
    @('0.09.0|0.9.0', 0),
    @('00.009.0000|0.9.0', 0),
    @(' 0.9.0|0.9.0', -2),
    @('0.9.0 |0.9.0', -2),
    @('0.9.0| 0.9.0', -2),
    @('0.9. 0|0.9.0', -2),
    @('v|0.9.0', -2),
    @('0.9.0|v', -2),
    @('999999999.0.0|999999998.0.0', 1),
    @('0.0.999999999|0.0.999999999', 0),
    @('1000000000.0.0|1.0.0', -2),
    @('0.0.0000000001|0.0.1', -2)
)
try {
    foreach ($c in $cases) {
        $r = Get-Compare $c[0]
        Assert-True ($r.rc -eq 0 -and $r.value -eq $c[1]) "'$($c[0])' = $($c[1]) (rc $($r.rc), got $($r.value))"
    }
    Assert-True (-not (Test-Path $decoy)) 'version runs created no install folder'

    # A test switch without /RESULTFILE= has nowhere to report: it must fail visibly (exit 9), not succeed silently.
    foreach ($sw in @('/VERSIONTEST="1.0.0|1.0.0"', '/URLTEST="default|v1|x|y"')) {
        $rc = Invoke-Setup -Exe $exe -Args @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/DIR=`"$decoy`"", $sw)
        Assert-True ($rc -eq 9) "$($sw.Split('=')[0]) without /RESULTFILE= exits 9 (got $rc)"
    }

    # An empty /VERSIONTEST= is not a test run: Setup carries on as a normal silent install, which the decoy folder (no game
    # exe) refuses with exit 7, and no comparison result is written.
    Assert-NoRealCoCFix
    $res = Get-ResultFile 'empty.txt'
    $rc = Invoke-Setup -Exe $exe -Args @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/DIR=`"$decoy`"", '/VERSIONTEST=', "/RESULTFILE=`"$res`"")
    $text = if (Test-Path $res) { Get-Content $res -Raw } else { '' }
    Assert-True ($rc -eq 7 -and $text -match '^7 game not found' -and $text -notmatch 'result=') "empty /VERSIONTEST= falls through to the install flow (rc $rc, '$($text.Trim())')"
    Assert-True ($null -eq (Get-CoCFixUninstallEntry)) 'the fall-through run registered nothing'
}
finally {
    Remove-Item $decoy -Recurse -Force -ErrorAction SilentlyContinue
}
if ($script:Failures) { Write-Host "$($script:Failures) failure(s)"; exit 1 }
Write-Host 'PASS'
