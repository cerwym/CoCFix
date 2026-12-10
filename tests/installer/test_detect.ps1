# Game detection tests: runs the installer with /DETECTRESULT against fake Steam/GOG trees.
#   pwsh tests\installer\test_detect.ps1 [-NoBuild]
param([switch]$NoBuild)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')

$script = Join-Path $script:Root 'build\installer.ps1'
$exe = if ($NoBuild) { & $script -NoBuild } else { & $script }
$exe = @($exe)[-1]
Assert-True (Test-Path $exe) "installer built: $exe"

$tmp = Join-Path $env:TEMP ("cocfix-det-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Force $tmp | Out-Null
$none = Join-Path $tmp 'nonexistent'

# Makes <library>\steamapps\common\<installdir>\Engine\CoCMainWin32.exe and the manifest.
function New-SteamGame {
    param([string]$Library, [string]$InstallDir = 'Call of Cthulhu', [switch]$NoManifest, [switch]$NoExe)
    $apps = Join-Path $Library 'steamapps'
    $engine = Join-Path $apps "common\$InstallDir\Engine"
    New-Item -ItemType Directory -Force $engine | Out-Null
    if (-not $NoExe) { Set-Content (Join-Path $engine 'CoCMainWin32.exe') 'x' -Encoding ascii }
    if (-not $NoManifest) {
        $acf = "`"AppState`"`n{`n`t`"appid`"`t`t`"22340`"`n`t`"installdir`"`t`t`"$InstallDir`"`n}`n"
        Set-Content (Join-Path $apps 'appmanifest_22340.acf') $acf -Encoding ascii
    }
    $engine
}

# Writes libraryfolders.vdf under <root>\steamapps listing the given libraries (doubled backslashes).
function Set-Libraries {
    param([string]$Root, [string[]]$Libraries)
    New-Item -ItemType Directory -Force (Join-Path $Root 'steamapps') | Out-Null
    $s = "`"libraryfolders`"`n{`n"
    $i = 0
    foreach ($l in $Libraries) {
        $s += "`t`"$i`"`n`t{`n`t`t`"path`"`t`t`"$($l.Replace('\', '\\'))`"`n`t`t`"label`"`t`t`"`"`n`t}`n"
        $i++
    }
    $s += "}`n"
    Set-Content (Join-Path $Root 'steamapps\libraryfolders.vdf') $s -Encoding ascii
}

function Get-Detect {
    param([string]$Steam, [string]$Gog)
    # /DIR points at a scratch folder so a run that does not stop after detection cannot touch a real game folder.
    $decoy = Join-Path $tmp 'decoy'
    $out = Get-ResultFile 'detect.txt'
    $rc = Invoke-Setup -Exe $exe -Args @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/STEAMPATH=`"$Steam`"", "/GOGPATH=`"$Gog`"", "/DETECTRESULT=`"$out`"", "/DIR=`"$decoy`"")
    $r = @{ rc = $rc; edition = $null; dir = $null }
    if (Test-Path $out) {
        foreach ($line in Get-Content $out) {
            if ($line -match '^edition=(.*)$') { $r.edition = $Matches[1] }
            if ($line -match '^dir=(.*)$') { $r.dir = $Matches[1] }
        }
    }
    $r
}

try {
    # (a) game in the default library
    $a = Join-Path $tmp 'a'
    $eng = New-SteamGame -Library $a
    Set-Libraries -Root $a -Libraries @($a)
    $r = Get-Detect -Steam $a -Gog $none
    Assert-True ($r.rc -eq 0 -and $r.edition -eq 'Steam' -and $r.dir -eq $eng) "(a) default library: Steam, $eng (got $($r.edition), $($r.dir))"

    # (a2) SteamPath as stored in the registry: forward slashes and a trailing slash
    $r = Get-Detect -Steam (($a.Replace('\', '/')) + '/') -Gog $none
    Assert-True ($r.edition -eq 'Steam' -and $r.dir -eq $eng) "(a2) forward-slash SteamPath with trailing slash: Steam (got $($r.edition), $($r.dir))"

    # (b) game only in a second library (the Steam root has no manifest, so the VDF lookup is required), doubled backslashes
    $b = Join-Path $tmp 'b'; $b2 = Join-Path $tmp 'b lib2'
    Set-Libraries -Root $b -Libraries @($b, $b2)
    $eng = New-SteamGame -Library $b2
    $r = Get-Detect -Steam $b -Gog $none
    Assert-True ($r.edition -eq 'Steam' -and $r.dir -eq $eng) "(b) second library: Steam, $eng (got $($r.edition), $($r.dir))"

    # (c) renamed install folder
    $c = Join-Path $tmp 'c'
    $eng = New-SteamGame -Library $c -InstallDir 'CoC Renamed'
    Set-Libraries -Root $c -Libraries @($c)
    $r = Get-Detect -Steam $c -Gog $none
    Assert-True ($r.edition -eq 'Steam' -and $r.dir -eq $eng) "(c) renamed installdir: Steam, $eng (got $($r.edition), $($r.dir))"

    # (d) no manifest
    $d = Join-Path $tmp 'd'
    New-SteamGame -Library $d -NoManifest | Out-Null
    Set-Libraries -Root $d -Libraries @($d)
    $r = Get-Detect -Steam $d -Gog $none
    Assert-True ($r.rc -eq 0 -and $r.edition -eq 'none' -and $r.dir -eq '') "(d) no manifest: none (got $($r.edition), '$($r.dir)')"

    # (e) manifest but no CoCMainWin32.exe
    $e = Join-Path $tmp 'e'
    New-SteamGame -Library $e -NoExe | Out-Null
    Set-Libraries -Root $e -Libraries @($e)
    $r = Get-Detect -Steam $e -Gog $none
    Assert-True ($r.edition -eq 'none') "(e) manifest without exe: none (got $($r.edition))"

    # (f) GOG via /GOGPATH (exe lives in <game>\Engine, as in the real GOG install)
    $g = Join-Path $tmp 'gog game'
    New-Item -ItemType Directory -Force (Join-Path $g 'Engine') | Out-Null
    Set-Content (Join-Path $g 'Engine\CoCMainWin32.exe') 'x' -Encoding ascii
    $r = Get-Detect -Steam $none -Gog $g
    Assert-True ($r.edition -eq 'GOG' -and $r.dir -eq (Join-Path $g 'Engine')) "(f) GOG: edition and Engine dir (got $($r.edition), $($r.dir))"

    # (g) Steam wins when both exist
    $r = Get-Detect -Steam $a -Gog $g
    Assert-True ($r.edition -eq 'Steam') "(g) Steam preferred over GOG (got $($r.edition))"

    # (h) GOG folder without exe
    $g2 = Join-Path $tmp 'gog empty'
    New-Item -ItemType Directory -Force $g2 | Out-Null
    $r = Get-Detect -Steam $none -Gog $g2
    Assert-True ($r.edition -eq 'none') "(h) GOG folder without exe: none (got $($r.edition))"

    # (i) nothing anywhere
    $r = Get-Detect -Steam $none -Gog $none
    Assert-True ($r.rc -eq 0 -and $r.edition -eq 'none') "(i) neither: none (got $($r.edition))"
    Assert-True ($null -eq (Get-CoCFixUninstallEntry)) '(j) detect-only runs registered no uninstall entry'
    Assert-True (-not (Test-Path (Join-Path $tmp 'decoy\dinput8.dll'))) '(k) detect-only runs installed no files'

    # Silent validation of /DIR= (these runs really install, into scratch folders only).
    Assert-NoRealCoCFix
    function Invoke-SilentDir {
        param([string]$Dir, [string]$Steam = $none, [string]$Result = '')
        $a = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/STEAMPATH=`"$Steam`"", "/GOGPATH=`"$none`"")
        if ($Dir) { $a += "/DIR=`"$Dir`"" }
        if ($Result) { $a += "/RESULTFILE=`"$Result`"" }
        Invoke-Setup -Exe $exe -Args $a
    }
    $bad = Join-Path $tmp 'badengine'
    New-Item -ItemType Directory -Force $bad | Out-Null
    $res = Get-ResultFile 'refusal.txt'
    $rc = Invoke-SilentDir -Dir $bad -Result $res
    Assert-True ($rc -eq 7) "(l) silent /DIR without exe is refused with exit 7 (rc $rc)"
    Assert-True (-not (Test-Path (Join-Path $bad 'dinput8.dll')) -and $null -eq (Get-CoCFixUninstallEntry)) '(l) nothing installed'
    Assert-True ((Test-Path $res) -and ((Get-Content $res -Raw) -match '^7 game not found')) '(l) refusal reason written to /RESULTFILE='
    Remove-Item (Split-Path $res -Parent) -Recurse -Force -ErrorAction SilentlyContinue
    $res = Get-ResultFile 'refusal.txt'
    $rc = Invoke-SilentDir -Dir '' -Result $res
    Assert-True ($rc -eq 7 -and $null -eq (Get-CoCFixUninstallEntry)) "(m) silent, no /DIR, nothing detected: refused with exit 7 (rc $rc)"
    Assert-True ((Test-Path $res) -and ((Get-Content $res -Raw) -match '^7 game not found')) '(m) refusal reason written to /RESULTFILE='
    Assert-True (-not (Test-Path (Join-Path $env:LOCALAPPDATA 'CoCFix-game-not-found'))) '(m) placeholder folder not created'
    Remove-Item (Split-Path $res -Parent) -Recurse -Force -ErrorAction SilentlyContinue
    $good = Join-Path $tmp 'goodengine'
    New-Item -ItemType Directory -Force $good | Out-Null
    Set-Content (Join-Path $good 'CoCMainWin32.exe') 'x' -Encoding ascii
    $rc = Invoke-SilentDir -Dir $good
    Assert-True ($rc -eq 0 -and (Test-Path (Join-Path $good 'dinput8.dll'))) "(n) silent /DIR with exe installs (rc $rc)"

    # (o) GOG game root that is a drive root: Engine folder is "Z:\Engine", not "Z:\\Engine" (SUBST drive onto a scratch folder).
    $rootGame = Join-Path $tmp 'rootgame'
    New-Item -ItemType Directory -Force (Join-Path $rootGame 'Engine') | Out-Null
    Set-Content (Join-Path $rootGame 'Engine\CoCMainWin32.exe') 'x' -Encoding ascii
    $gogDrive = New-SubstDrive $rootGame
    try {
        $r = Get-Detect -Steam $none -Gog "$gogDrive\"
        Assert-True ($r.rc -eq 0 -and $r.edition -eq 'GOG' -and $r.dir -eq "$gogDrive\Engine") "(o) GOG root '$gogDrive\': GOG, $gogDrive\Engine (got $($r.edition), $($r.dir))"
    } finally { Remove-SubstDrive $gogDrive }

    # (p) /DIR="Z:\" where the game's Engine folder is a drive root: Setup's own folder validation rejects a drive root
    # (exit 1, before any CoCFix code runs), so the run must end without installing anything.
    $rootEngine = Join-Path $tmp 'rootengine'
    New-Item -ItemType Directory -Force $rootEngine | Out-Null
    Set-Content (Join-Path $rootEngine 'CoCMainWin32.exe') 'x' -Encoding ascii
    $engDrive = New-SubstDrive $rootEngine
    try {
        $rc = Invoke-SilentDir -Dir "$engDrive\"
        Assert-True ($rc -eq 1) "(p) silent /DIR=`"$engDrive\`" is refused by Setup with exit 1 (rc $rc)"
        Assert-True (-not (Test-Path (Join-Path $rootEngine 'dinput8.dll')) -and -not (Test-Path (Join-Path $rootEngine 'CoCFix'))) '(p) nothing installed into the drive root'
    } finally { Remove-SubstDrive $engDrive }
} finally {
    if ($script:GuardChecked) { Get-CoCFixUninstallEntry | ForEach-Object { Remove-Item $_.PSPath -Force -ErrorAction SilentlyContinue } }
    Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
}
if ($script:Failures) { Write-Host "$($script:Failures) failure(s)"; exit 1 }
Write-Host 'PASS'
