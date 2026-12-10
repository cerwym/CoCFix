# Update check (/CHECKUPDATE, /UPDATEURL=) against a local fake GitHub (fake_github.ps1). No request leaves the machine.
#   pwsh tests\installer\test_update.ps1 [-NoBuild]
param([switch]$NoBuild)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
$ver = Get-SourceVersion

function Get-NextVersion([string]$V) { $p = [int[]]($V -split '\.'); "$($p[0]).$($p[1]).$($p[2] + 1)" }
function Get-LowerVersion([string]$V) {
    $p = [int[]]($V -split '\.')
    if ($p[2] -gt 0) { $p[2]-- } elseif ($p[1] -gt 0) { $p[1]--; $p[2] = 0 } elseif ($p[0] -gt 0) { $p[0]--; $p[1] = 0; $p[2] = 0 } else { throw 'no lower version than 0.0.0' }
    $p -join '.'
}
function Find-IsccPath {
    $c = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($c) { return $c.Source }
    foreach ($d in @((Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6'), (Join-Path $env:ProgramFiles 'Inno Setup 6'), (Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6'))) {
        $p = Join-Path $d 'ISCC.exe'
        if (Test-Path $p) { return $p }
    }
    throw 'ISCC.exe not found'
}
function Get-FreePort {
    $l = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
    $l.Start(); $port = $l.LocalEndpoint.Port; $l.Stop(); $port
}

$script = Join-Path $script:Root 'build\installer.ps1'
$exe = if ($NoBuild) { & $script -NoBuild } else { & $script }
$exe = @($exe)[-1]
Assert-True (Test-Path $exe) "installer built: $exe"
$lowVer = Get-LowerVersion $ver
$lowExe = @(& $script -NoBuild -Version $lowVer)[-1]
Assert-True (Test-Path $lowExe) "installer $lowVer built: $lowExe"

Assert-NoRealCoCFix
$work = Join-Path $env:TEMP ("cocfix-upd-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Force $work | Out-Null
$marker = Join-Path $work 'stub-ran.txt'
$stub = Join-Path $work 'stub.exe'
$silent = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART')
$servers = @()
$games = @()

# The "newer release" setup exe: a real PE (an Inno setup) that writes its command line to $marker when run.
& (Find-IsccPath) "/DMarkerFile=$marker" "/O$work" '/Fstub' (Join-Path $PSScriptRoot 'stub_setup.iss') | Out-Null
Assert-True ($LASTEXITCODE -eq 0 -and (Test-Path $stub)) 'stub setup exe compiled'

function Start-Fake {
    param([string]$Scenario)
    $port = Get-FreePort
    $log = Join-Path $work "req-$Scenario-$port.log"
    $ready = Join-Path $work "ready-$Scenario-$port"
    New-Item -ItemType File $log | Out-Null
    $proc = Start-Process pwsh -PassThru -WindowStyle Hidden -ArgumentList @('-NoProfile', '-File', (Join-Path $PSScriptRoot 'fake_github.ps1'),
        '-Port', $port, '-Scenario', $Scenario, '-Version', $ver, '-StubExe', $stub, '-LogFile', $log, '-ReadyFile', $ready)
    $script:servers += $proc
    if ($Scenario -ne 'unreachable') {
        if (-not (Wait-Until { Test-Path $ready } 20)) { throw "fake server '$Scenario' did not start" }
    }
    @{ Port = $port; Log = $log; Url = "http://127.0.0.1:$port"; Proc = $proc }
}
# Setup temp folders (%TEMP%\is-*.tmp, left behind when the run ends through ExitProcess) holding a downloaded setup exe.
function Get-TmpExeFolders {
    @(Get-ChildItem $env:TEMP -Directory -Filter 'is-*.tmp' -ErrorAction SilentlyContinue |
        Where-Object { Test-Path (Join-Path $_.FullName 'CoCFix-*-setup.exe') } | ForEach-Object { $_.FullName })
}
function Get-RequestCount($s) { @(Get-Content $s.Log | Where-Object { $_ }).Count }

# Runs the installer exe with /CHECKUPDATE; returns rc, result-file text, whether the stub ran and its command line
# (the stub writes it in the ANSI code page, so non-ASCII characters such as the accent in the game folder read back as '?').
function Invoke-Check {
    param([string]$Exe = $exe, [string]$UpdateUrl, [string]$Engine, [string[]]$Extra = @('/CHECKUPDATE'), [string[]]$Mode = $silent, [int]$Wait = 3)
    Remove-Item $marker -Force -ErrorAction SilentlyContinue
    $res = Get-ResultFile 'result.txt'
    $a = $Mode + $Extra + @("/UPDATEURL=$UpdateUrl", "/RESULTFILE=`"$res`"")
    if ($Engine) { $a += "/DIR=`"$Engine`"" }
    $rc = Invoke-Setup -Exe $Exe -Args $a
    $ran = Wait-Until { Test-Path $marker } $Wait
    $reason = if (Test-Path $res) { (Get-Content $res -Raw).Trim() } else { '' }
    Remove-Item (Split-Path $res -Parent) -Recurse -Force -ErrorAction SilentlyContinue
    @{ rc = $rc; reason = $reason; ran = $ran; cmd = $(if ($ran) { (Get-Content $marker -Raw) } else { '' }) }
}

try {
    $game = New-FakeGame; $games += $game
    $engine = Join-Path $game 'Engine'

    # newer: download, verify, launch with the same /DIR and silent flags, exit 11
    $s = Start-Fake 'newer'
    $r = Invoke-Check -UpdateUrl $s.Url -Engine $engine
    Assert-True ($r.rc -eq 11) "newer: exit 11 (got $($r.rc), '$($r.reason)')"
    Assert-True ($r.ran) 'newer: verified setup exe was launched (marker written)'
    Assert-True ($r.cmd -match '/VERYSILENT' -and $r.cmd -match '/SUPPRESSMSGBOXES') "newer: silent flags passed on (got '$($r.cmd)')"
    Assert-True ($r.cmd -like ('*/DIR="' + (Split-Path $game -Parent) + '*Cthulhu\Engine"*')) "newer: /DIR passed on (got '$($r.cmd)')"
    Assert-True ($r.cmd -notmatch 'CHECKUPDATE') 'newer: /CHECKUPDATE not passed on'
    Assert-True ($r.reason -match '^11 ') "newer: result file starts with 11 (got '$($r.reason)')"
    $log = [string](Get-Content $s.Log -Raw)
    Assert-True ($log -match 'GET /repos/cerwym/CoCFix/releases/latest') 'newer: release API path requested'
    Assert-True ($log -match 'SHA256SUMS\.txt' -and $log -match 'setup\.exe') 'newer: sums file and setup exe requested'
    Assert-True ($log -notmatch 'UA=\s*$' -and $log -notmatch $env:USERNAME) 'newer: User-Agent present, user name not sent'
    Assert-True (-not (Test-Path (Join-Path $engine 'dinput8.dll'))) 'newer: nothing installed by the checking run'
    Assert-True ($null -eq (Get-CoCFixUninstallEntry)) 'newer: no uninstall entry'

    # same / older / suffix: up to date, exit 10, nothing launched
    foreach ($sc in 'same', 'older', 'suffix') {
        $s = Start-Fake $sc
        $r = Invoke-Check -UpdateUrl $s.Url -Engine $engine
        Assert-True ($r.rc -eq 10) "${sc}: exit 10 (got $($r.rc), '$($r.reason)')"
        Assert-True (-not $r.ran) "${sc}: nothing launched"
        Assert-True ($r.reason -match '^10 ') "${sc}: result file starts with 10 (got '$($r.reason)')"
        Assert-True ((Get-RequestCount $s) -eq 1) "${sc}: only the release document was requested (got $(Get-RequestCount $s))"
    }

    # failures: exit 7, reason in the result file, nothing launched
    $before = Get-TmpExeFolders
    $s = Start-Fake 'badhash'
    $r = Invoke-Check -UpdateUrl $s.Url -Engine $engine
    Assert-True (@(Get-TmpExeFolders | Where-Object { $before -notcontains $_ }).Count -eq 0) 'badhash: downloaded exe deleted from the Setup temp folder'
    Assert-True ($r.rc -eq 7) "badhash: exit 7 (got $($r.rc), '$($r.reason)')"
    Assert-True ($r.reason -match '^7 .*hash') "badhash: result file mentions the hash (got '$($r.reason)')"
    Assert-True (-not $r.ran) 'badhash: nothing launched'

    # sums-file formats and asset-list quirks that must still succeed
    foreach ($sc in 'sumscrlf', 'sumsstar', 'badfirst') {
        $s = Start-Fake $sc
        $r = Invoke-Check -UpdateUrl $s.Url -Engine $engine
        Assert-True ($r.rc -eq 11 -and $r.ran) "${sc}: exit 11 and launch (rc $($r.rc), '$($r.reason)')"
    }
    # asset URLs that leave the base are refused before anything is downloaded
    foreach ($sc in 'otherhost', 'otherport') {
        $s = Start-Fake $sc
        $r = Invoke-Check -UpdateUrl $s.Url -Engine $engine
        Assert-True ($r.rc -eq 7 -and $r.reason -match '^7 .*not allowed' -and -not $r.ran) "${sc}: exit 7, no launch (rc $($r.rc), '$($r.reason)')"
        Assert-True ((Get-RequestCount $s) -eq 1) "${sc}: only the release document was requested (got $(Get-RequestCount $s))"
    }

    $s = Start-Fake 'nohash'
    $r = Invoke-Check -UpdateUrl $s.Url -Engine $engine
    Assert-True ($r.rc -eq 7 -and $r.reason -match '^7 .*hash' -and -not $r.ran) "nohash: exit 7, no launch (rc $($r.rc), '$($r.reason)')"
    Assert-True (([string](Get-Content $s.Log -Raw)) -notmatch 'setup\.exe') 'nohash: setup exe not downloaded without a hash'

    $s = Start-Fake 'noasset'
    $r = Invoke-Check -UpdateUrl $s.Url -Engine $engine
    Assert-True ($r.rc -eq 7 -and $r.reason -match '^7 ' -and -not $r.ran) "noasset: exit 7, no launch (rc $($r.rc), '$($r.reason)')"

    $s = Start-Fake 'badjson'
    $r = Invoke-Check -UpdateUrl $s.Url -Engine $engine
    Assert-True ($r.rc -eq 7 -and $r.reason -match '^7 ' -and -not $r.ran) "badjson: exit 7, no launch (rc $($r.rc), '$($r.reason)')"

    $s = Start-Fake 'unreachable'
    $r = Invoke-Check -UpdateUrl $s.Url -Engine $engine
    Assert-True ($r.rc -eq 7 -and $r.reason -match '^7 ' -and -not $r.ran) "unreachable: exit 7, no launch (rc $($r.rc), '$($r.reason)')"

    # /UPDATEURL accepts only http on 127.0.0.1 or localhost (optional numeric port, no userinfo, no path)
    $s = Start-Fake 'newer'
    $bad = @(
        'http://example.com', 'https://example.com', 'https://127.0.0.1', 'ftp://127.0.0.1',
        'http://127.0.0.1.evil.com', 'http://localhost.evil.com', "http://localhost@127.0.0.1:$($s.Port)",
        "http://127.0.0.1@evil.com:$($s.Port)", "http://127.0.0.1:$($s.Port)@evil.com", "http://127.0.0.1:$($s.Port).evil.com",
        "http://127.0.0.1:$($s.Port)\@evil.com", "http://127.0.0.1:$($s.Port)/x/..", "http://127.0.0.1:$($s.Port)?x=1", 'http://', 'http://127.0.0.1:abc',
        'http://127.0.0.1:', 'http://[::1]', 'http://127.0.0.2', 'http://0.0.0.0', 'http://LOCALHOST.', '127.0.0.1')
    foreach ($u in $bad) {
        $r = Invoke-Check -UpdateUrl $u -Engine $engine -Wait 0
        Assert-True ($r.rc -eq 7 -and $r.reason -match '^7 update url not allowed' -and -not $r.ran) "rejected '$u' (rc $($r.rc), '$($r.reason)')"
    }
    Assert-True ((Get-RequestCount $s) -eq 0) "rejected URLs made no request to the fake server (got $(Get-RequestCount $s))"
    # accepted: localhost with a port, trailing slash
    $s2 = Start-Fake 'same'
    $r = Invoke-Check -UpdateUrl "http://localhost:$($s2.Port)/" -Engine $engine
    Assert-True ($r.rc -eq 10) "accepted http://localhost:<port>/ (rc $($r.rc), '$($r.reason)')"

    # port range 1-65535
    foreach ($u in 'http://127.0.0.1:0', 'http://127.0.0.1:65536', 'http://127.0.0.1:99999', 'http://127.0.0.1:00000') {
        $r = Invoke-Check -UpdateUrl $u -Engine $engine -Wait 0
        Assert-True ($r.rc -eq 7 -and $r.reason -match '^7 update url not allowed.*1 to 65535') "port out of range rejected '$u' (rc $($r.rc), '$($r.reason)')"
    }
    $r = Invoke-Check -UpdateUrl 'http://127.0.0.1:65535' -Engine $engine -Wait 0
    Assert-True ($r.rc -eq 7 -and $r.reason -notmatch 'url not allowed') "port 65535 accepted (fails later: '$($r.reason)')"

    # asset URL pin (URLTEST aid: base|tag|asset name|url)
    $pin = 'https://github.com/cerwym/CoCFix/releases/download'
    $cases = @(
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', "$pin/v1.2.3/CoCFix-1.2.3-setup.exe", 'ok'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', 'https://github.com/Cerwym/CoCFix/releases/download/v1.2.3/CoCFix-1.2.3-setup.exe', 'ok'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', 'HTTPS://GITHUB.COM/CERWYM/COCFIX/RELEASES/DOWNLOAD/v1.2.3/CoCFix-1.2.3-setup.exe', 'ok'),
        @('default', 'v1.2.3', 'SHA256SUMS.txt', "$pin/v1.2.3/SHA256SUMS.txt", 'ok'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', 'https://github.com/evil/CoCFix/releases/download/v1.2.3/CoCFix-1.2.3-setup.exe', 'denied'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', 'https://github.com/cerwym/Other/releases/download/v1.2.3/CoCFix-1.2.3-setup.exe', 'denied'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', "$pin/v1.2.4/CoCFix-1.2.3-setup.exe", 'denied'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', "$pin/v1.2.3/x/CoCFix-1.2.3-setup.exe", 'denied'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', "$pin/v1.2.3/CoCFix-1.2.3-setup.exe?x=1", 'denied'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', "$pin/v1.2.3/CoCFix-1.2.3-setup.exe#x", 'denied'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', "$pin/v1.2.3/CoCFix-1.2.3-setup.exe/", 'denied'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', "http://github.com/cerwym/CoCFix/releases/download/v1.2.3/CoCFix-1.2.3-setup.exe", 'denied'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', "$pin/v1.2.3/%2e%2e/CoCFix-1.2.3-setup.exe", 'denied'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', "$pin/v1.2.3/CoCFix-1.2.3-setup%2eexe", 'denied'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', "$pin/v1.2.3/CoCFix-1.2.3-SETUP.exe", 'denied'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', "$pin/v1.2.3/CoCFix-1.2.3-setup.exe", 'ok'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', "$pin/v1.2.3/SHA256SUMS.txt", 'denied'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', 'https://github.com.evil.com/cerwym/CoCFix/releases/download/v1.2.3/CoCFix-1.2.3-setup.exe', 'denied'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', 'https://github.com@evil.com/cerwym/CoCFix/releases/download/v1.2.3/CoCFix-1.2.3-setup.exe', 'denied'),
        @('default', 'v1.2.3/../x', 'CoCFix-1.2.3-setup.exe', "$pin/v1.2.3/../x/CoCFix-1.2.3-setup.exe", 'denied'),
        @('default', 'v1.2.3', 'CoCFix-1.2.3-setup.exe', '', 'denied'),
        @('http://127.0.0.1:5000', 'v1.2.3', 'a.exe', 'http://127.0.0.1:5000/any/a.exe', 'ok'),
        @('http://127.0.0.1:5000', 'v1.2.3', 'a.exe', 'http://127.0.0.1:5001/any/a.exe', 'denied'),
        @('http://127.0.0.1:5000', 'v1.2.3', 'a.exe', 'http://localhost:5000/any/a.exe', 'denied'),
        @('http://127.0.0.1:5000', 'v1.2.3', 'a.exe', 'http://127.0.0.1:50001/a.exe', 'denied'),
        @('http://example.com', 'v1.2.3', 'a.exe', 'http://example.com/a.exe', 'denied')
    )
    foreach ($c in $cases) {
        $res = Get-ResultFile 'url.txt'
        $rc = Invoke-Setup -Exe $exe -Args @("/VERYSILENT", "/SUPPRESSMSGBOXES", "/URLTEST=`"$($c[0])|$($c[1])|$($c[2])|$($c[3])`"", "/RESULTFILE=`"$res`"")
        $got = if (Test-Path $res) { (Get-Content $res -Raw).Trim() } else { '' }
        Assert-True ($rc -eq 0 -and $got -eq "result=$($c[4])") "pin $($c[4]): $($c[3]) (rc $rc, '$got')"
        Remove-Item (Split-Path $res -Parent) -Recurse -Force -ErrorAction SilentlyContinue
    }

    # rejection also applies when /UPDATEURL is given without /CHECKUPDATE
    $r = Invoke-Check -UpdateUrl 'http://example.com' -Engine $engine -Extra @() -Wait 0
    Assert-True ($r.rc -eq 7 -and $r.reason -match '^7 update url not allowed') "rejected without /CHECKUPDATE (rc $($r.rc), '$($r.reason)')"

    # silent install without /CHECKUPDATE never touches the network, and the check compares with the installed version
    Remove-TestInstall $game; $games = @()
    $game = New-FakeGame; $games += $game
    $engine = Join-Path $game 'Engine'
    $s = Start-Fake 'same'
    $res = Get-ResultFile 'result.txt'
    $rc = Invoke-Setup -Exe $lowExe -Args ($silent + @("/DIR=`"$engine`"", "/UPDATEURL=$($s.Url)", "/RESULTFILE=`"$res`""))
    Assert-True ($rc -eq 0) "silent install of $lowVer without /CHECKUPDATE: rc 0 (got $rc)"
    Assert-True ((Get-RequestCount $s) -eq 0) "silent install without /CHECKUPDATE made no request (got $(Get-RequestCount $s))"
    Remove-Item (Split-Path $res -Parent) -Recurse -Force -ErrorAction SilentlyContinue
    $e = Get-CoCFixUninstallEntry
    Assert-True ($e -and $e.GetValue('DisplayVersion') -eq $lowVer) "installed version is $lowVer"
    # the release is $ver; the bundled version of $exe is also $ver, so only the installed $lowVer makes it newer
    $r = Invoke-Check -UpdateUrl $s.Url -Engine $engine
    Assert-True ($r.rc -eq 11 -and $r.ran) "installed $lowVer vs release ${ver}: exit 11 and launch (rc $($r.rc), '$($r.reason)')"
} finally {
    foreach ($p in $servers) { if ($p -and -not $p.HasExited) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue } }
    foreach ($g in $games) { Remove-TestInstall $g }
    Get-CoCFixUninstallEntry | ForEach-Object { Remove-Item $_.PSPath -Force -ErrorAction SilentlyContinue }
    Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
}
if ($script:Failures) { Write-Host "$($script:Failures) failure(s)"; exit 1 }
Write-Host 'PASS'
