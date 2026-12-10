# Cut a release locally: work out the next version from the commits, update the version in
# src\platform\common.h and README.md, regenerate CHANGELOG.md, commit and tag. Pushes nothing.
#   .\build\release.ps1            dry run (prints the next version and the notes)
#   .\build\release.ps1 -Apply     do it
# Needs git-cliff (https://git-cliff.org): winget install --id orhun.git-cliff -e (add --scope machine from an elevated shell)
param([switch]$Apply)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
if (-not (Get-Command git-cliff -ErrorAction SilentlyContinue)) { throw 'git-cliff not found (winget install --id orhun.git-cliff -e)' }
if (-not (git tag --list 'v[0-9]*')) {
    throw 'no v* release tag found: git-cliff needs the previous release tag to work out the next version (tag the last release, for example: git tag -a v<version> <commit>)'
}
$next = (git cliff --bumped-version).Trim()
$ver = $next.TrimStart('v')
Write-Host "Next version: $ver"
git cliff --unreleased --tag $next
if (-not $Apply) { Write-Host '(dry run, pass -Apply to commit and tag)'; return }
if (git status --porcelain) { throw 'working tree not clean' }
$h = Join-Path $root 'src\platform\common.h'
(Get-Content $h -Raw) -replace 'COCFIX_VERSION "[^"]+"', "COCFIX_VERSION `"$ver`"" | Set-Content $h -NoNewline
$r = Join-Path $root 'README.md'
(Get-Content $r -Raw) -replace 'Version \*\*[^*]+\*\*', "Version **$ver**" | Set-Content $r -NoNewline
git cliff --tag $next -o CHANGELOG.md
git add src/platform/common.h README.md CHANGELOG.md
git commit -m "chore(release): $ver"
git tag -a $next -m "CoCFix $ver"
Write-Host "Tagged $next. Review, then push with: git push origin master --follow-tags"
