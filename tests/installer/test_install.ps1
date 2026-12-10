# Installs CoCFix silently into a fake game folder and checks the result.
#   pwsh tests\installer\test_install.ps1 [-NoBuild]
param([switch]$NoBuild)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
$ver = Get-SourceVersion

$script = Join-Path $script:Root 'build\installer.ps1'
if (-not (Test-Path $script)) { Write-Host "FAIL missing $script"; exit 1 }
$exe = if ($NoBuild) { & $script -NoBuild } else { & $script }
$exe = @($exe)[-1]
Assert-True (Test-Path $exe) "installer built: $exe"

# Version metadata of the setup exe itself (it is what a code-signing service sees and what Explorer shows).
$svi = (Get-Item $exe).VersionInfo
Assert-True ($svi.ProductName.Trim() -eq 'CoCFix') "setup exe ProductName is CoCFix (got '$($svi.ProductName.Trim())')"
Assert-True ($svi.ProductVersion.Trim() -eq $ver) "setup exe ProductVersion (text) is $ver (got '$($svi.ProductVersion.Trim())')"
Assert-True ($svi.FileVersion.Trim() -eq "$ver.0") "setup exe FileVersion is $ver.0 (got '$($svi.FileVersion.Trim())')"
Assert-True ($svi.CompanyName.Trim() -eq 'CoCFix') "setup exe CompanyName is CoCFix (got '$($svi.CompanyName.Trim())')"
Assert-True ($svi.FileDescription.Trim() -eq 'CoCFix installer') "setup exe FileDescription (got '$($svi.FileDescription.Trim())')"

Assert-NoRealCoCFix
$game = New-FakeGame
$engine = Join-Path $game 'Engine'
$log = Get-ResultFile 'setup.log'
try {
    $rc = Invoke-Setup -Exe $exe -Args @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/DIR=`"$engine`"", "/LOG=`"$log`"")
    Assert-True ($rc -eq 0) "setup exit code 0 (got $rc)"
    $dll = Join-Path $engine 'dinput8.dll'
    Assert-True (Test-Path $dll) 'Engine\dinput8.dll exists'
    if (Test-Path $dll) {
        $vi = (Get-Item $dll).VersionInfo
        Assert-True ($vi.ProductName -eq 'CoCFix') "ProductName is CoCFix (got '$($vi.ProductName)')"
        Assert-True ($vi.FileVersion -eq "$ver.0") "FileVersion is $ver.0 (got '$($vi.FileVersion)')"
    }
    Assert-True (Test-Path (Join-Path $engine 'cocfix.ini')) 'Engine\cocfix.ini exists'
    Assert-True (Test-Path (Join-Path $engine 'CoCFix\README.md')) 'Engine\CoCFix\README.md exists'
    Assert-True (Test-Path (Join-Path $engine 'CoCFix\LICENSE.txt')) 'Engine\CoCFix\LICENSE.txt exists'
    Assert-True (Test-Path (Join-Path $engine 'CoCFix\SETTINGS.md')) 'Engine\CoCFix\SETTINGS.md exists'
    $e = Get-CoCFixUninstallEntry
    Assert-True ($null -ne $e) 'HKCU uninstall key exists'
    if ($e) { Assert-True ($e.GetValue('DisplayVersion') -eq $ver) "DisplayVersion is $ver (got '$($e.GetValue('DisplayVersion'))')" }

    # Uninstall and confirm cleanup.
    $unins = Get-ChildItem (Join-Path $engine 'CoCFix') -Filter 'unins*.exe' | Select-Object -First 1
    Assert-True ($null -ne $unins) 'uninstaller present under Engine\CoCFix'
    if ($unins) {
        $rc = Invoke-Setup -Exe $unins.FullName -Args @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART')
        Assert-True ($rc -eq 0) "uninstall exit code 0 (got $rc)"
        Assert-True (Wait-Until { -not (Test-Path $dll) }) 'dinput8.dll removed'
        Assert-True (Test-Path (Join-Path $engine 'cocfix.ini')) 'cocfix.ini kept on uninstall'
        Assert-True (Wait-Until { -not (Test-Path (Join-Path $engine 'CoCFix')) }) 'Engine\CoCFix is gone after uninstall'
        Assert-True ($null -eq (Get-CoCFixUninstallEntry)) 'uninstall key removed'
    }
} finally {
    Remove-TestInstall $game
}
if ($script:Failures) { Write-Host "$($script:Failures) failure(s)"; exit 1 }
Write-Host 'PASS'
