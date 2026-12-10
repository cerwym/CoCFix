# Upgrade, foreign DLL, downgrade, locked DLL and uninstall behaviour, each against a fresh fake game.
#   pwsh tests\installer\test_upgrade.ps1 [-NoBuild]
param([switch]$NoBuild)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
$ver = Get-SourceVersion

# A version lower than the source version (for the downgrade case).
function Get-LowerVersion([string]$V) {
    $p = [int[]]($V -split '\.')
    if ($p[2] -gt 0) { $p[2]-- } elseif ($p[1] -gt 0) { $p[1]--; $p[2] = 0 } elseif ($p[0] -gt 0) { $p[0]--; $p[1] = 0; $p[2] = 0 } else { throw 'no lower version than 0.0.0' }
    $p -join '.'
}

$script = Join-Path $script:Root 'build\installer.ps1'
$exe = if ($NoBuild) { & $script -NoBuild } else { & $script }
$exe = @($exe)[-1]
Assert-True (Test-Path $exe) "installer built: $exe"
$lowVer = Get-LowerVersion $ver
$lowExe = @(& $script -NoBuild -Version $lowVer)[-1]
Assert-True (Test-Path $lowExe) "installer $lowVer built: $lowExe"
$srcDll = Get-TestDll
$srcSha = Get-Sha $srcDll

Assert-NoRealCoCFix
$silent = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART')
$placeholder = 'some other mod'
$resDirs = @()

# Runs the installer silently into $engine; returns @{ rc; reason } (reason is the /RESULTFILE= text, or '').
function Invoke-Install {
    param([string]$Exe, [string]$Engine, [string[]]$Extra = @())
    $res = Get-ResultFile 'result.txt'
    $script:resDirs += Split-Path $res -Parent
    $rc = Invoke-Setup -Exe $Exe -Args ($silent + @("/DIR=`"$Engine`"", "/RESULTFILE=`"$res`"") + $Extra)
    $reason = if (Test-Path $res) { "$(Get-Content $res -Raw)".Trim() } else { '' }
    @{ rc = $rc; reason = $reason }
}

# Runs a scenario against a fresh fake game and always cleans the registry entry and temp folder.
function Invoke-Case {
    param([scriptblock]$Body)
    $game = New-FakeGame
    try { & $Body $game (Join-Path $game 'Engine') }
    finally { Remove-TestInstall $game }
}

function Start-Uninstall {
    param([string]$Engine)
    $unins = Get-ChildItem (Join-Path $Engine 'CoCFix') -Filter 'unins*.exe' | Select-Object -First 1
    if (-not $unins) { return $false }
    (Invoke-Setup -Exe $unins.FullName -Args $silent) -eq 0
}

try {
    # (a) reinstall over the same version keeps user data and replaces the DLL
    Invoke-Case {
        param($game, $engine)
        $r = Invoke-Install $exe $engine
        Assert-True ($r.rc -eq 0) "(a) first install rc 0 (got $($r.rc))"
        $ini = Join-Path $engine 'cocfix.ini'
        Add-Content $ini "`n; user edit"
        $prof = Join-Path $engine 'cocfix_lighting\x\profile.ini'
        New-Item -ItemType Directory -Force (Split-Path $prof) | Out-Null
        Set-Content $prof 'mine' -Encoding ascii
        $dll = Join-Path $engine 'dinput8.dll'
        [IO.File]::AppendAllText($dll, 'tamper')
        Assert-True ((Get-Sha $dll) -ne $srcSha) '(a) test DLL differs from the shipped one'
        $r = Invoke-Install $exe $engine
        Assert-True ($r.rc -eq 0) "(a) reinstall rc 0 (got $($r.rc), '$($r.reason)')"
        Assert-True ((Get-Sha $dll) -eq $srcSha) '(a) DLL replaced by the shipped one'
        Assert-True ((Get-Content $ini -Raw) -match 'user edit') '(a) cocfix.ini kept'
        Assert-True ((Get-Content $prof -Raw).Trim() -eq 'mine') '(a) cocfix_lighting kept'
        Assert-True (-not (Test-Path (Join-Path $engine 'dinput8.dll.bak'))) '(a) own DLL is not backed up'
    }

    # (b) foreign DLL: silent refuses, /FORCEREPLACE backs it up and replaces it
    Invoke-Case {
        param($game, $engine)
        $dll = Join-Path $engine 'dinput8.dll'
        Set-Content $dll $placeholder -Encoding ascii
        $before = Get-Sha $dll
        $r = Invoke-Install $exe $engine
        Assert-True ($r.rc -eq 7) "(b) silent foreign DLL exits 7 (got $($r.rc))"
        Assert-True ($r.reason -match '^7 .*foreign') "(b) result file says foreign (got '$($r.reason)')"
        Assert-True ((Get-Sha $dll) -eq $before) '(b) foreign DLL untouched'
        Assert-True (-not (Test-Path (Join-Path $engine 'cocfix.ini'))) '(b) nothing installed'
        Assert-True ($null -eq (Get-CoCFixUninstallEntry)) '(b) no uninstall entry'
        $r = Invoke-Install $exe $engine @('/FORCEREPLACE')
        Assert-True ($r.rc -eq 0) "(b) /FORCEREPLACE exits 0 (got $($r.rc), '$($r.reason)')"
        $bak = Join-Path $engine 'dinput8.dll.bak'
        Assert-True ((Get-Sha $bak) -eq $before) '(b) dinput8.dll.bak holds the foreign DLL'
        Assert-True ((Get-Sha $dll) -eq $srcSha) '(b) CoCFix DLL installed'

        # (b2) a second foreign DLL while a different .bak exists: refused, even with /FORCEREPLACE
        Set-Content $dll 'a third mod' -Encoding ascii
        $r = Invoke-Install $exe $engine @('/FORCEREPLACE')
        Assert-True ($r.rc -eq 7 -and $r.reason -match '^7 .*backup') "(b2) differing existing .bak refused (rc $($r.rc), '$($r.reason)')"
        Assert-True ((Get-Sha $bak) -eq $before) '(b2) existing .bak untouched'
    }

    # (b3) /FORCEREPLACE twice with the same foreign DLL: the identical .bak is reused
    Invoke-Case {
        param($game, $engine)
        $dll = Join-Path $engine 'dinput8.dll'
        Set-Content $dll $placeholder -Encoding ascii
        $before = Get-Sha $dll
        $r = Invoke-Install $exe $engine @('/FORCEREPLACE')
        Assert-True ($r.rc -eq 0) "(b3) first forced install rc 0 (got $($r.rc))"
        Copy-Item (Join-Path $engine 'dinput8.dll.bak') $dll -Force
        $r = Invoke-Install $exe $engine @('/FORCEREPLACE')
        Assert-True ($r.rc -eq 0) "(b3) second forced install reuses the identical .bak (rc $($r.rc), '$($r.reason)')"
        Assert-True ((Get-Sha (Join-Path $engine 'dinput8.dll.bak')) -eq $before) '(b3) .bak unchanged'
        Assert-True (Start-Uninstall $engine) '(b3) uninstaller exits 0'
        Assert-True (Wait-Until { (Get-Sha $dll) -eq $before }) '(b3) original foreign DLL restored'
    }

    # (i) a stale unrelated .bak next to an own DLL survives install and uninstall
    Invoke-Case {
        param($game, $engine)
        $r = Invoke-Install $exe $engine
        Assert-True ($r.rc -eq 0) "(i) install rc 0 (got $($r.rc))"
        $bak = Join-Path $engine 'dinput8.dll.bak'
        Set-Content $bak 'stale leftovers' -Encoding ascii
        $stale = Get-Sha $bak
        $r = Invoke-Install $exe $engine
        Assert-True ($r.rc -eq 0) "(i) upgrade over own DLL with a stale .bak rc 0 (got $($r.rc))"
        Assert-True (Start-Uninstall $engine) '(i) uninstaller exits 0'
        Assert-True (Wait-Until { -not (Test-Path (Join-Path $engine 'dinput8.dll')) }) '(i) DLL slot removed, stale .bak not restored over it'
        Assert-True ((Get-Sha $bak) -eq $stale) '(i) stale .bak untouched'
    }

    # (d2) locked foreign DLL on a first install: nothing is created
    Invoke-Case {
        param($game, $engine)
        $dll = Join-Path $engine 'dinput8.dll'
        Set-Content $dll $placeholder -Encoding ascii
        $fs = [IO.File]::Open($dll, 'Open', 'ReadWrite', 'None')
        try { $r = Invoke-Install $exe $engine @('/FORCEREPLACE') } finally { $fs.Dispose() }
        Assert-True ($r.rc -eq 7 -and $r.reason -match '^7 locked') "(d2) locked foreign DLL refused (rc $($r.rc), '$($r.reason)')"
        Assert-True (-not (Test-Path (Join-Path $engine 'CoCFix'))) '(d2) Engine\CoCFix not created'
        Assert-True ($null -eq (Get-CoCFixUninstallEntry)) '(d2) no uninstall entry'
        Assert-True (-not (Test-Path (Join-Path $engine 'dinput8.dll.bak'))) '(d2) no .bak'
    }

    # (f) Engine folder without write access: refused as "no write access", nothing installed
    Invoke-Case {
        param($game, $engine)
        $user = "$env:USERDOMAIN\$env:USERNAME"
        & icacls $engine /deny "${user}:(OI)(CI)(W)" | Out-Null
        try { $r = Invoke-Install $exe $engine }
        finally { & icacls $engine /remove:d $user | Out-Null }
        Assert-True ($r.rc -eq 7 -and $r.reason -match '^7 no write access') "(f) unwritable Engine refused (rc $($r.rc), '$($r.reason)')"
        Assert-True ($r.reason -match 'ALLUSERS') '(f) reason names /ALLUSERS'
        Assert-True (-not (Test-Path (Join-Path $engine 'dinput8.dll'))) '(f) nothing installed'
        Assert-True ($null -eq (Get-CoCFixUninstallEntry)) '(f) no uninstall entry'
    }

    # (g) a stale /RESULTFILE= is replaced: a successful run leaves "0 installed"
    Invoke-Case {
        param($game, $engine)
        $res = Get-ResultFile 'result.txt'
        $script:resDirs += Split-Path $res -Parent
        Set-Content $res '7 stale refusal' -Encoding ascii
        $rc = Invoke-Setup -Exe $exe -Args ($silent + @("/DIR=`"$engine`"", "/RESULTFILE=`"$res`""))
        Assert-True ($rc -eq 0) "(g) install rc 0 (got $rc)"
        Assert-True ((Get-Content $res -Raw).Trim() -eq '0 installed') "(g) result file says 0 installed (got '$((Get-Content $res -Raw).Trim())')"
    }

    # (h) install fails after the backup was made (Engine\CoCFix\README.md is a folder). The DLL is installed last, so it is
    # still the foreign one: the backup this run created is removed again, together with its marker.
    Invoke-Case {
        param($game, $engine)
        $dll = Join-Path $engine 'dinput8.dll'
        Set-Content $dll $placeholder -Encoding ascii
        $before = Get-Sha $dll
        New-Item -ItemType Directory -Force (Join-Path $engine 'CoCFix\README.md') | Out-Null
        $r = Invoke-Install $exe $engine @('/FORCEREPLACE')
        Assert-True ($r.rc -ne 0) "(h) install failed as arranged (rc $($r.rc))"
        Assert-True ((Get-Sha $dll) -eq $before) '(h) DLL not replaced (the branch under test)'
        Assert-True (-not (Test-Path (Join-Path $engine 'dinput8.dll.bak'))) '(h) .bak removed'
        Assert-True (-not (Test-Path (Join-Path $engine 'CoCFix\bak.sha256'))) '(h) bak.sha256 removed'
    }

    # (h2) same failure while a stale marker already existed: the marker is overwritten by this run, so it is removed with the .bak
    Invoke-Case {
        param($game, $engine)
        $dll = Join-Path $engine 'dinput8.dll'
        Set-Content $dll $placeholder -Encoding ascii
        New-Item -ItemType Directory -Force (Join-Path $engine 'CoCFix\README.md') | Out-Null
        Set-Content (Join-Path $engine 'CoCFix\bak.sha256') 'stale marker' -Encoding ascii
        $r = Invoke-Install $exe $engine @('/FORCEREPLACE')
        Assert-True ($r.rc -ne 0) "(h2) install failed as arranged (rc $($r.rc))"
        Assert-True (-not (Test-Path (Join-Path $engine 'dinput8.dll.bak'))) '(h2) .bak removed'
        Assert-True (-not (Test-Path (Join-Path $engine 'CoCFix\bak.sha256'))) '(h2) overwritten marker removed with the .bak'
    }

    # (j) ProductName scan limit: a CoCFix DLL padded past 64 MB is not read and counts as foreign; a small padding still counts as own
    Invoke-Case {
        param($game, $engine)
        $dll = Join-Path $engine 'dinput8.dll'
        foreach ($c in @(@{ mb = 1; rc = 0; tag = 'own' }, @{ mb = 65; rc = 7; tag = 'foreign' })) {
            Copy-Item $srcDll $dll -Force
            $fs = [IO.File]::Open($dll, 'Open', 'Write')
            try { $fs.SetLength((Get-Item $dll).Length + [int64]$c.mb * 1MB) } finally { $fs.Dispose() }
            $r = Invoke-Install $exe $engine
            Assert-True ($r.rc -eq $c.rc) "(j) CoCFix DLL padded by $($c.mb) MB is classified $($c.tag) (rc $($r.rc), '$($r.reason)')"
            if ($c.rc -eq 7) { Assert-True ($r.reason -match '^7 foreign') '(j) refusal says foreign' }
        }
    }
    # (c) downgrade: the installed CoCFix DLL is newer than the installer
    Invoke-Case {
        param($game, $engine)
        $r = Invoke-Install $exe $engine
        Assert-True ($r.rc -eq 0) "(c) install of $ver rc 0 (got $($r.rc))"
        $dll = Join-Path $engine 'dinput8.dll'
        $before = Get-Sha $dll
        Add-Content (Join-Path $engine 'cocfix.ini') "`n; keep"
        $r = Invoke-Install $lowExe $engine
        Assert-True ($r.rc -eq 7) "(c) installing $lowVer over $ver exits 7 (got $($r.rc))"
        Assert-True ($r.reason -match '^7 .*downgrade') "(c) result file says downgrade (got '$($r.reason)')"
        Assert-True ((Get-Sha $dll) -eq $before) '(c) installed DLL untouched'
        $e = Get-CoCFixUninstallEntry
        Assert-True ($e -and $e.GetValue('DisplayVersion') -eq $ver) "(c) registered version still $ver"
    }

    # (d) DLL held open (game running): refused, nothing changed
    Invoke-Case {
        param($game, $engine)
        $r = Invoke-Install $exe $engine
        Assert-True ($r.rc -eq 0) "(d) install rc 0 (got $($r.rc))"
        $dll = Join-Path $engine 'dinput8.dll'
        $ini = Join-Path $engine 'cocfix.ini'
        Add-Content $ini "`n; keep"
        $iniBefore = Get-Sha $ini
        $before = Get-Sha $dll
        $fs = [IO.File]::Open($dll, 'Open', 'ReadWrite', 'None')
        try {
            $r = Invoke-Install $exe $engine
        } finally { $fs.Dispose() }
        Assert-True ($r.rc -eq 7) "(d) locked DLL exits 7 (got $($r.rc))"
        Assert-True ($r.reason -match '^7 .*locked') "(d) result file says locked (got '$($r.reason)')"
        Assert-True ((Get-Sha $dll) -eq $before) '(d) DLL unchanged'
        Assert-True ((Get-Sha $ini) -eq $iniBefore) '(d) cocfix.ini unchanged'
    }

    # (e) silent uninstall without a backup
    Invoke-Case {
        param($game, $engine)
        $r = Invoke-Install $exe $engine
        Assert-True ($r.rc -eq 0) "(e) install rc 0 (got $($r.rc))"
        $dll = Join-Path $engine 'dinput8.dll'
        $ini = Join-Path $engine 'cocfix.ini'
        $prof = Join-Path $engine 'cocfix_lighting\x\profile.ini'
        New-Item -ItemType Directory -Force (Split-Path $prof) | Out-Null
        Set-Content $prof 'mine' -Encoding ascii
        Assert-True (Start-Uninstall $engine) '(e) uninstaller exits 0'
        Assert-True (Wait-Until { -not (Test-Path $dll) }) '(e) dinput8.dll removed'
        Assert-True (Wait-Until { -not (Test-Path (Join-Path $engine 'CoCFix')) }) '(e) Engine\CoCFix removed'
        Assert-True (Test-Path $ini) '(e) cocfix.ini kept'
        Assert-True (Test-Path $prof) '(e) cocfix_lighting kept'
        Assert-True (Wait-Until { $null -eq (Get-CoCFixUninstallEntry) }) '(e) uninstall key removed'
    }

    # (e2) silent uninstall restores the backup
    Invoke-Case {
        param($game, $engine)
        $dll = Join-Path $engine 'dinput8.dll'
        Set-Content $dll $placeholder -Encoding ascii
        $orig = Get-Sha $dll
        $r = Invoke-Install $exe $engine @('/FORCEREPLACE')
        Assert-True ($r.rc -eq 0) "(e2) forced install rc 0 (got $($r.rc))"
        Assert-True (Start-Uninstall $engine) '(e2) uninstaller exits 0'
        Assert-True (Wait-Until { (Get-Sha $dll) -eq $orig }) '(e2) original dinput8.dll restored'
        Assert-True (-not (Test-Path (Join-Path $engine 'dinput8.dll.bak'))) '(e2) .bak consumed'
        Assert-True (Wait-Until { -not (Test-Path (Join-Path $engine 'CoCFix')) }) '(e2) Engine\CoCFix removed'
    }
} finally {
    foreach ($d in $resDirs) { Remove-Item $d -Recurse -Force -ErrorAction SilentlyContinue }
}
if ($script:Failures) { Write-Host "$($script:Failures) failure(s)"; exit 1 }
Write-Host 'PASS'
