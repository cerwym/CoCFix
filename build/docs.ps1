# Generates the API documentation with Doxygen into out\docs\html.
#   .\build\docs.ps1
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$dox = (Get-Command doxygen -ErrorAction SilentlyContinue).Source
if (-not $dox) { $dox = 'C:\Program Files\doxygen\bin\doxygen.exe' }
if (-not (Test-Path $dox)) { throw 'doxygen not found (winget install DimitriVanHeesch.Doxygen)' }
New-Item -ItemType Directory -Force (Join-Path $root 'out\docs') | Out-Null
Push-Location $root
try { & $dox (Join-Path $PSScriptRoot 'Doxyfile') } finally { Pop-Location }
if ($LASTEXITCODE -ne 0) { throw "doxygen failed ($LASTEXITCODE)" }
$w = Join-Path $root 'out\docs\warnings.txt'
$n = if (Test-Path $w) { (Get-Content $w | Measure-Object -Line).Lines } else { 0 }
Write-Host "Generated out\docs\html\index.html ($n warning lines, see out\docs\warnings.txt)"
