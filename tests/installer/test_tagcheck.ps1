# build\ci.ps1 must refuse a release tag that differs from COCFIX_VERSION (the check runs before anything is built),
# whichever stage is requested.
#   pwsh tests\installer\test_tagcheck.ps1 [-NoBuild]
param([switch]$NoBuild)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
$ci = Join-Path $script:Root 'build\ci.ps1'
$dist = Join-Path $script:Root 'out\dist'
$aside = Join-Path $script:Root 'out\dist.tagcheck-saved'
$dll = Get-TestDll

# out\dist is moved aside for the runs (restored in finally), so "nothing was packaged" is proven by the folder staying absent.
if (Test-Path $aside) {
    # Left by a crashed run: it holds the real out\dist. Restore it (only when out\dist is gone) or stop.
    if (Test-Path $dist) { Write-Host "FAIL $aside is left over from an earlier run and $dist exists; resolve by hand"; exit 1 }
    Move-Item $aside $dist
}
if (Test-Path $dist) { Move-Item $dist $aside }
try {
    foreach ($extra in @('-SkipBuild', "-Stage Package -DllPath '$dll'", '-Stage Hash', '-Stage Build')) {
        $out = & pwsh -NoProfile -Command "`$env:GITHUB_REF_TYPE='tag'; `$env:GITHUB_REF_NAME='v0.0.0-mismatch'; & '$ci' $extra" 2>&1 | Out-String
        Assert-True ($LASTEXITCODE -ne 0) "ci.ps1 $extra fails for a mismatching tag"
        Assert-True ($out -match 'does not match COCFIX_VERSION') "ci.ps1 $extra names the version mismatch"
        Assert-True (-not (Test-Path $dist)) "ci.ps1 $extra packaged nothing (out\dist was not created)"
        Assert-True ($out -notmatch 'Packaged') "ci.ps1 $extra printed no packaging line"
    }
} finally {
    Remove-Item $dist -Recurse -Force -ErrorAction SilentlyContinue
    if (Test-Path $aside) { Move-Item $aside $dist }
}
if ($script:Failures) { Write-Host "$($script:Failures) failure(s)"; exit 1 }
Write-Host 'PASS'
