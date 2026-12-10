# Shared helpers for the installer tests (dot-source this file).
$script:Root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$script:UninstallKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall'

function Get-SourceVersion {
    $h = Get-Content (Join-Path $script:Root 'src\platform\common.h') -Raw
    $m = [regex]::Match($h, 'COCFIX_VERSION "(\d+\.\d+\.\d+)"')
    if (-not $m.Success) { throw 'COCFIX_VERSION not found' }
    $m.Groups[1].Value
}

# Creates <tmp>\<unique>\Call of Cthulhu\Engine\CoCMainWin32.exe (placeholder) and returns the game root.
# The name has a space and an accented character on purpose.
function New-FakeGame {
    param([string]$Name = 'Café Cthulhu')
    $base = Join-Path $env:TEMP ("cocfix-inst-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
    $game = Join-Path $base $Name
    New-Item -ItemType Directory -Force (Join-Path $game 'Engine') | Out-Null
    Set-Content (Join-Path $game 'Engine\CoCMainWin32.exe') 'placeholder' -Encoding ascii
    $game
}

$script:GuardChecked = $false

# The DLL the installer under test packages: COCFIX_DLL (set by run_all.ps1 -DllPath) or the build output.
function Get-TestDll {
    if ($env:COCFIX_DLL) { (Resolve-Path -LiteralPath $env:COCFIX_DLL).Path } else { Join-Path $script:Root 'out\build\dinput8.dll' }
}

# Aborts when a CoCFix uninstall entry already exists under HKCU or HKLM (64-bit and WOW6432Node), so tests never overwrite or remove a real install.
function Assert-NoRealCoCFix {
    $e = Get-CoCFixUninstallEntry
    if (-not $e) {
        foreach ($k in @('HKLM:\Software\Microsoft\Windows\CurrentVersion\Uninstall', 'HKLM:\Software\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall')) {
            $e = Get-ChildItem $k -ErrorAction SilentlyContinue | Where-Object { $_.GetValue('DisplayName') -eq 'CoCFix' } | Select-Object -First 1
            if ($e) { break }
        }
    }
    if ($e) { throw "A CoCFix install is registered ($($e.PSChildName)); remove it before running the installer tests." }
    $script:GuardChecked = $true
}

# Runs the installer/uninstaller and returns its exit code.
# Installer runs (not detect-only, not an uninstaller) require Assert-NoRealCoCFix to have passed first.
function Invoke-Setup {
    param([Parameter(Mandatory)][string]$Exe, [string[]]$Args = @())
    $detectOnly = [bool]($Args | Where-Object { $_ -like '/DETECTRESULT=*' -or $_ -like '/VERSIONTEST=*' -or $_ -like '/URLTEST=*' })
    $isUninstaller = (Split-Path $Exe -Leaf) -like 'unins*'
    if (-not $detectOnly -and -not $isUninstaller -and -not $script:GuardChecked) {
        throw 'Invoke-Setup: call Assert-NoRealCoCFix before running an installer.'
    }
    # Never open a window: every real run must be silent (detect-only switches end the run before any window exists).
    if (-not $detectOnly -and -not ($Args | Where-Object { $_ -eq '/VERYSILENT' -or $_ -eq '/SILENT' })) {
        throw 'Invoke-Setup: refusing to start Setup without /VERYSILENT or /SILENT (it would open a window).'
    }
    $p = Start-Process -FilePath $Exe -ArgumentList $Args -Wait -PassThru
    $p.ExitCode
}

# Path of a file the installer may write for a test (e.g. a /LOG file); created fresh per call.
function Get-ResultFile {
    param([string]$Name = 'result.txt')
    $dir = Join-Path $env:TEMP ("cocfix-res-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
    New-Item -ItemType Directory -Force $dir | Out-Null
    Join-Path $dir $Name
}

# Finds the uninstall registry entry of CoCFix (HKCU), or $null.
function Get-CoCFixUninstallEntry {
    Get-ChildItem $script:UninstallKey -ErrorAction SilentlyContinue |
        Where-Object { $_.GetValue('DisplayName') -eq 'CoCFix' } | Select-Object -First 1
}

# Polls until the condition script block returns true; $false after the timeout.
function Wait-Until {
    param([Parameter(Mandatory)][scriptblock]$Condition, [int]$TimeoutSeconds = 10)
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    while ($true) {
        if (& $Condition) { return $true }
        if ((Get-Date) -ge $deadline) { return $false }
        Start-Sleep -Milliseconds 200
    }
}

# SHA-256 of a file as hex, or $null when it does not exist.
function Get-Sha {
    param([string]$Path)
    if (Test-Path -LiteralPath $Path) { (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash } else { $null }
}

# Maps a free drive letter onto a scratch folder under %TEMP% (SUBST) so a test can use a drive root such as "Z:\" without
# touching a real folder. Returns "Z:". Pair with Remove-SubstDrive in a finally block.
function New-SubstDrive {
    param([Parameter(Mandatory)][string]$Path)
    $full = (Resolve-Path -LiteralPath $Path).Path
    if (-not $full.StartsWith($env:TEMP, [StringComparison]::OrdinalIgnoreCase)) { throw "New-SubstDrive: '$full' is not under $env:TEMP" }
    $used = (Get-PSDrive -PSProvider FileSystem).Name
    foreach ($l in [char[]]'ZYXWVUTSRQPONMLKJIHGFED') {
        if ($used -contains [string]$l) { continue }
        & subst "${l}:" $full | Out-Null
        if ($LASTEXITCODE -eq 0) { return "${l}:" }
    }
    throw 'New-SubstDrive: no free drive letter'
}

function Remove-SubstDrive {
    param([string]$Drive)
    if ($Drive) { & subst $Drive /D | Out-Null }
}

# Removes the HKCU uninstall entry and the temp folder of a test run.
function Remove-TestInstall {
    param([string]$Game)
    Get-CoCFixUninstallEntry | ForEach-Object { Remove-Item $_.PSPath -Force -ErrorAction SilentlyContinue }
    if ($Game) { Remove-Item (Split-Path $Game -Parent) -Recurse -Force -ErrorAction SilentlyContinue }
}

$script:Failures = 0
function Assert-True {
    param([bool]$Cond, [string]$Msg)
    if ($Cond) { Write-Host "  ok   $Msg" } else { Write-Host "  FAIL $Msg"; $script:Failures++ }
}
