# Runs every installer test (test_*.ps1 in this folder) in its own pwsh process, silent only, and stops at the first failure.
#   pwsh tests\installer\run_all.ps1 [-NoBuild] [-DllPath <file>]
# -NoBuild is passed to each test (they then use the existing out\build\dinput8.dll). -DllPath tests the installer built around
# that DLL instead (for example a code-signed one); it implies -NoBuild and is handed to the tests through COCFIX_DLL.
# Invoke-Setup in common.ps1 refuses to start Setup without /VERYSILENT or /SILENT, so no run can open a window and wait for a click.
param([switch]$NoBuild, [string]$DllPath = '')
$ErrorActionPreference = 'Stop'
if ($DllPath) {
    $env:COCFIX_DLL = (Resolve-Path -LiteralPath $DllPath).Path
    $NoBuild = [switch]$true
}
$tests = Get-ChildItem $PSScriptRoot -Filter 'test_*.ps1' | Sort-Object Name
if (-not $tests) { Write-Host 'FAIL no installer tests found'; exit 1 }
$summary = @()
foreach ($t in $tests) {
    Write-Host "=== $($t.Name)"
    $sw = [Diagnostics.Stopwatch]::StartNew()
    $a = @('-NoProfile', '-File', $t.FullName)
    if ($NoBuild) { $a += '-NoBuild' }
    & pwsh @a
    $rc = $LASTEXITCODE
    $summary += [pscustomobject]@{ Test = $t.Name; Result = $(if ($rc -eq 0) { 'PASS' } else { 'FAIL' }); Seconds = [int]$sw.Elapsed.TotalSeconds }
    if ($rc -ne 0) {
        $summary | Format-Table -AutoSize | Out-Host
        Write-Host "FAIL $($t.Name) (exit $rc); remaining tests skipped"
        exit 1
    }
}
$summary | Format-Table -AutoSize | Out-Host
Write-Host "PASS $($tests.Count) installer test file(s)"
