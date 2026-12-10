# Stand-in for the GitHub releases API, served on 127.0.0.1 with System.Net.HttpListener (no admin rights needed).
#   pwsh tests\installer\fake_github.ps1 -Port <n> -Scenario <name> -Version X.Y.Z -StubExe <file> -LogFile <file> -ReadyFile <file>
# Scenarios (Version is the version of the installer under test):
#   newer      release Version+1 (patch), correct SHA256SUMS.txt
#   same       release Version
#   older      release lower than Version
#   badhash    release Version+1, the sums file lists a wrong hash for the setup exe
#   nohash     release Version+1, the sums file has no line for the setup exe
#   noasset    release Version+1 without the setup exe asset
#   otherhost  release Version+1 whose asset URLs name localhost instead of the 127.0.0.1 base (must be refused)
#   otherport  release Version+1 whose asset URLs name another port (must be refused)
#   badfirst   release Version+1 whose asset list starts with an unusable browser_download_url (backslash) before the good ones
#   sumscrlf   release Version+1 with CRLF line endings in SHA256SUMS.txt
#   sumsstar   release Version+1 with the binary-mode form "<hash> *<name>" and CRLF line endings
#   badjson    answer that is not a release document
#   suffix     tag_name "v<Version+1>-beta1" (ignored by the installer)
#   unreachable nothing listens on the port (the script exits at once)
# Every request is appended to -LogFile as "<method> <path> UA=<user agent>". The file named by -ReadyFile is created
# once the listener accepts connections. The server runs until the process is stopped.
param(
    [Parameter(Mandatory)][int]$Port,
    [Parameter(Mandatory)][ValidateSet('newer', 'same', 'older', 'badhash', 'nohash', 'noasset', 'otherhost', 'otherport', 'badfirst', 'sumscrlf', 'sumsstar', 'badjson', 'suffix', 'unreachable')][string]$Scenario,
    [Parameter(Mandatory)][string]$Version,
    [Parameter(Mandatory)][string]$StubExe,
    [Parameter(Mandatory)][string]$LogFile,
    [Parameter(Mandatory)][string]$ReadyFile
)
$ErrorActionPreference = 'Stop'
if ($Scenario -eq 'unreachable') { exit 0 }

$p = [int[]]($Version -split '\.')
function Format-Ver([int[]]$V) { $V -join '.' }
$next = Format-Ver @($p[0], $p[1], ($p[2] + 1))
$prev = if ($p[2] -gt 0) { Format-Ver @($p[0], $p[1], ($p[2] - 1)) } elseif ($p[1] -gt 0) { Format-Ver @($p[0], ($p[1] - 1), 0) } else { Format-Ver @($p[0], 0, 0) }

$relVer = switch ($Scenario) { 'same' { $Version } 'older' { $prev } default { $next } }
$tag = if ($Scenario -eq 'suffix') { "v$next-beta1" } else { "v$relVer" }
$exeName = "CoCFix-$relVer-setup.exe"
$base = "http://127.0.0.1:$Port"
$exeBytes = [IO.File]::ReadAllBytes($StubExe)
$exeHash = (Get-FileHash -LiteralPath $StubExe -Algorithm SHA256).Hash.ToLowerInvariant()
$sumsHash = if ($Scenario -eq 'badhash') { ('0' * 63) + '1' } else { $exeHash }
$crlf = $Scenario -in 'sumscrlf', 'sumsstar'
$sums = if ($Scenario -eq 'nohash') { ('1' * 64) + "  CoCFix-$relVer.zip`n" } else { "$sumsHash  $exeName`n" + ('2' * 64) + "  CoCFix-$relVer.zip`n" }

if ($Scenario -eq 'sumsstar') { $sums = "$sumsHash *$exeName`n" + ('2' * 64) + " *CoCFix-$relVer.zip`n" }
if ($crlf) { $sums = $sums -replace "`n", "`r`n" }

# Asset URLs follow the shape GitHub uses: <base>/<owner>/<repo>/releases/download/<tag>/<asset name>.
$assetBase = switch ($Scenario) { 'otherhost' { "http://localhost:$Port" } 'otherport' { "http://127.0.0.1:$($Port + 1)" } default { $base } }
$dl = "$assetBase/cerwym/CoCFix/releases/download/$tag"
$assets = @()
if ($Scenario -eq 'badfirst') { $assets += @{ name = 'junk'; browser_download_url = 'http://bad\value/junk' } }
if ($Scenario -ne 'noasset') { $assets += @{ name = $exeName; browser_download_url = "$dl/$exeName" } }
$assets += @{ name = 'SHA256SUMS.txt'; browser_download_url = "$dl/SHA256SUMS.txt" }
$release = @{ tag_name = $tag; name = $tag; assets = $assets } | ConvertTo-Json -Depth 4
if ($Scenario -eq 'badjson') { $release = '{"message": "Not a release", "documentation_url": ' }

$listener = [System.Net.HttpListener]::new()
$listener.Prefixes.Add("$base/")
$listener.Start()
Set-Content -LiteralPath $ReadyFile -Value 'ready' -Encoding ascii
try {
    while ($listener.IsListening) {
        $ctx = $listener.GetContext()
        $req = $ctx.Request
        Add-Content -LiteralPath $LogFile -Value ("{0} {1} UA={2}" -f $req.HttpMethod, $req.Url.AbsolutePath, $req.UserAgent) -Encoding ascii
        $res = $ctx.Response
        $path = $req.Url.AbsolutePath
        $bytes = $null; $type = 'application/octet-stream'
        if ($path -eq '/repos/cerwym/CoCFix/releases/latest') {
            $bytes = [Text.Encoding]::UTF8.GetBytes($release); $type = 'application/json'
        } elseif ($path -eq "/cerwym/CoCFix/releases/download/$tag/SHA256SUMS.txt") {
            $bytes = [Text.Encoding]::ASCII.GetBytes($sums); $type = 'text/plain'
        } elseif ($path -eq "/cerwym/CoCFix/releases/download/$tag/$exeName") {
            $bytes = $exeBytes
        }
        if ($null -eq $bytes) { $res.StatusCode = 404; $bytes = [Text.Encoding]::ASCII.GetBytes('not found') }
        $res.ContentType = $type
        $res.ContentLength64 = $bytes.Length
        $res.OutputStream.Write($bytes, 0, $bytes.Length)
        $res.OutputStream.Close()
    }
} finally {
    $listener.Stop()
}
