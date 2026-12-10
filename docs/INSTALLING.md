# Installing

CoCFix ships as a setup program (`CoCFix-<version>-setup.exe`) and as a zip with the bare DLL. Both are on the [latest release](https://github.com/cerwym/CoCFix/releases/latest). The setup program finds the game, saves another mod's `dinput8.dll` before replacing it, registers an uninstaller and can check for newer releases. The zip needs a manual copy (see [Manual install](#manual-install)).

The setup program is not code-signed. Windows SmartScreen may show "Windows protected your PC" on first run; **More info** then **Run anyway** continues.

## Interactive install

1. Run `CoCFix-<version>-setup.exe`. No administrator rights are needed: the default is a per-user install (see [Privileges](#privileges)). Setup first shows the "Select Setup Install Mode" dialog (install for all users, or only for the current user).
2. The licence page. There is no welcome page.
3. The folder page is filled in with the game's `Engine` folder when a Steam or GOG install is found, and says which edition was detected. When nothing is found the folder must be chosen by hand: the folder that contains `CoCMainWin32.exe`. The **Next** button refuses a folder without that file.
4. Setup installs and finishes. There is no ready page.

If the folder already holds a `dinput8.dll` that is not a CoCFix build (for example another mod), Setup asks before replacing it. A yes saves the old file as `dinput8.dll.bak` first. If Setup is cancelled or fails before the install step while the old DLL is still in place, the `.bak` and marker file that this run created are removed again (the DLL is the last file Setup installs). If a newer CoCFix is installed than the one in this setup program, Setup asks before installing the older one over it.

The **Check for updates** button on the licence and folder pages asks GitHub for the latest release. When a newer one exists, Setup offers to download it, verifies it and starts it; this Setup then closes.

What is installed, all inside the game's `Engine` folder:

| File | Purpose |
|---|---|
| `dinput8.dll` | CoCFix itself |
| `cocfix.ini` | Settings stub, written only when the file is absent. A silent uninstall keeps it; an interactive uninstall asks whether to delete it. CoCFix fills in every missing key with its default when the game starts. |
| `CoCFix\README.md`, `CoCFix\LICENSE.txt`, `CoCFix\SETTINGS.md` | Documentation |
| `CoCFix\unins000.exe` and its data file | Uninstaller (also listed under Apps in Windows Settings as CoCFix) |

## Silent install

    CoCFix-<version>-setup.exe /VERYSILENT /SUPPRESSMSGBOXES /NORESTART

With no `/DIR=`, the detected `Engine` folder is used. A silent run never asks a question: situations that would be a prompt in the wizard end the run with exit code 7 instead.

### Switches

Standard Inno Setup switches:

| Switch | Meaning |
|---|---|
| `/VERYSILENT` | No wizard and no progress window. |
| `/SILENT` | No wizard; the progress window is shown. Treated as silent by every check below. |
| `/SUPPRESSMSGBOXES` | Message boxes that Setup would show are answered with their default. Use it with `/VERYSILENT`. |
| `/NORESTART` | Setup never restarts Windows. CoCFix does not request a restart. |
| `/DIR="<path>"` | The game's `Engine` folder (the one containing `CoCMainWin32.exe`). Without it the detected folder is used. |
| `/ALLUSERS` | Install for all users; needs administrator rights and writes the uninstall entry under HKLM. |
| `/CURRENTUSER` | Install for the current user (the default). |
| `/LOG="<file>"` | Write Inno's log, including every refusal and update-check outcome, to the file. |

CoCFix switches:

| Switch | Meaning |
|---|---|
| `/FORCEREPLACE` | Lets a silent run replace a `dinput8.dll` that is not CoCFix. The old file is saved as `dinput8.dll.bak` first. Without it the run ends with exit code 7 (`foreign`). It has no effect on CoCFix's own DLL. |
| `/CHECKUPDATE` | Does not install. Checks the latest GitHub release and ends the run with exit code 10 (up to date), 11 (a newer setup program was downloaded, verified and started) or 7 (the check failed). With `/DIR=`, the folder is passed on to the newer setup program, which is started with `/VERYSILENT /SUPPRESSMSGBOXES /NORESTART` when the check itself ran silent, and always with `/ALLUSERS` or `/CURRENTUSER` matching the mode of the check. See [Update check](#update-check). |
| `/RESULTFILE="<file>"` | Writes the outcome of a refused or update-check run to the file as `<code> <reason>` (for example `7 foreign: ...`), replacing earlier content. The file is emptied when the run starts, so it never shows an earlier run's outcome. A successful install writes `0 installed`. |

Test aids, meant for the installer's own tests and honoured in every mode:

| Switch | Meaning |
|---|---|
| `/STEAMPATH="<dir>"` | Replaces the Steam folder read from the registry. |
| `/GOGPATH="<dir>"` | Replaces the GOG game folder read from the registry. |
| `/DETECTRESULT="<file>"` | Writes `edition=Steam`, `GOG` or `none` and `dir=<Engine folder>` to the file and exits 0 without installing. |
| `/VERSIONTEST="a\|b"` | Writes `result=<n>` (-1, 0, 1, or -2 for an invalid version) to `/RESULTFILE=` and exits 0; without `/RESULTFILE=` it exits 9. An empty `/VERSIONTEST=` is ignored. |
| `/URLTEST="<base>\|<tag>\|<asset>\|<url>"` | Writes `result=ok` or `result=denied` to `/RESULTFILE=` for the update URL pinning rules and exits 0 (exit 9 without `/RESULTFILE=`). |
| `/UPDATEURL=<base>` | Replaces `https://api.github.com` for the update check. Only `http://127.0.0.1[:port]` and `http://localhost[:port]` are accepted; any other value ends the run with exit code 7 (`update url not allowed`). |

`/DETECTRESULT`, `/VERSIONTEST` and `/URLTEST`, and the update flow (`/CHECKUPDATE` and the **Check for updates** button), end the process through `ExitProcess`, which leaves Setup's temporary extraction folder (`is-*.tmp` under `%TEMP%`) behind. After an update the folder also holds the downloaded setup program, which is the one still running when the newer Setup starts. The folder is safe to delete once no Setup is running.

### Exit codes

| Code | Meaning |
|---|---|
| 0 | Installed (also the exit code of the test aids above). |
| 7 | Refused or failed; nothing was installed, or for a failed update check nothing was launched. The reason is in `/RESULTFILE=` and the log. See below. |
| 9 | `/VERSIONTEST` or `/URLTEST` was given without `/RESULTFILE=`, so there was nowhere to write the result. |
| 10 | `/CHECKUPDATE`: this version is the latest, or the latest release tag is not `MAJOR.MINOR.PATCH` (such as `v1.2.0-beta1`) and is ignored. |
| 11 | `/CHECKUPDATE`: a newer setup program was found, verified and started. Exit 11 means the newer setup was launched, not that it finished; it runs on its own after this process ends (a silent check starts it with `/VERYSILENT` and the same all-users or current-user mode as the check). |
| 1, 2, 3, 4, 5 | Inno Setup's own codes: 1 invalid command line or initialisation failed, 2 cancelled in the wizard before installation started, 3 fatal error while preparing to move to the install phase, 4 fatal error during installation, 5 cancelled by the user during installation. |

Inno's code 8 (restart needed) cannot occur: CoCFix never asks for a restart. Inno's code 6 (terminated by the debugger) is also possible.

Reasons behind exit code 7 (the text after the leading 7 in the result file starts with the keyword):

| Keyword | Cause |
|---|---|
| `game not found` | The folder does not contain `CoCMainWin32.exe` (no game detected and no valid `/DIR=`). |
| `foreign` | A `dinput8.dll` that is not a CoCFix build (no CoCFix version resource, or a file over 64 MB, which is not read) is in the folder and `/FORCEREPLACE` was not given (silent), or the user declined (interactive). |
| `downgrade` | A newer CoCFix than this setup program is installed. A silent run never downgrades. |
| `no write access` | A file cannot be created in the `Engine` folder, typically a folder under `Program Files (x86)` for a per-user install. Run Setup again and choose "Install for all users", or pass `/ALLUSERS`. |
| `locked` | The folder is writable, but `dinput8.dll` cannot be opened for writing, normally because the game is running. A read-only file gives the same result. |
| `backup` | `dinput8.dll.bak` exists with different content than the DLL in the way, or the backup could not be written. The file is never overwritten; move it away and run again. |
| `update failed` | The update check could not read the release, the release lacks the setup exe or `SHA256SUMS.txt`, an address was not allowed, the download failed, or the hash differed. |
| `update url not allowed` | `/UPDATEURL=` is not a loopback address. |

### Privileges

The default is a per-user install: the uninstall entry goes under HKCU and no prompt for elevation appears. `/ALLUSERS` asks for administrator rights and registers the uninstaller machine-wide. Writing into a game folder under `Program Files (x86)` can need elevation in both modes, depending on the folder's permissions.

## Detection

Setup looks for `Engine\CoCMainWin32.exe` and accepts a folder only when that file exists. The order is fixed:

1. Steam: the `SteamPath` value under `HKCU\Software\Valve\Steam` (or `/STEAMPATH=`). The game's app id is 22340. Setup reads `steamapps\appmanifest_22340.acf` in that Steam folder, then in every library listed in `steamapps\libraryfolders.vdf` (current format, where each entry has a `"path"` line), and takes `installdir` from the manifest. Only a manifest whose game folder holds `Engine\CoCMainWin32.exe` counts.
2. GOG: the `path` value under `HKLM\SOFTWARE\WOW6432Node\GOG.com\Games\1189711155` (or `/GOGPATH=`), which names the game's root folder.

The first match wins, so a machine with both editions installs into the Steam one unless `/DIR=` says otherwise.

## Update check

`/CHECKUPDATE` and the **Check for updates** button read `https://api.github.com/repos/cerwym/CoCFix/releases/latest`. The version compared against is the installed CoCFix (the `DisplayVersion` of its uninstall entry), or this setup program's own version when none is registered.

When the latest release is newer, Setup downloads `SHA256SUMS.txt` and the matching `CoCFix-<version>-setup.exe`, checks the exe against the hash listed in the sums file, and starts it without waiting.

Properties of the check:

- Silent runs reach the network only through `/CHECKUPDATE`. An ordinary install makes no request.
- The silent check uses Inno's built-in downloader. It sets no timeout of its own (WinHTTP's defaults apply) and sends Inno's own User-Agent, nothing about the user or the machine.
- The release document is trusted because it comes over HTTPS from `api.github.com`. Download addresses in it are pinned: only `https://github.com/cerwym/CoCFix/releases/download/<tag>/<file>` for the release's own tag is accepted; anything else ends the check with exit code 7.
- `SHA256SUMS.txt` proves integrity (the exe is the one the release lists), not authenticity: it is hosted next to the exe, so whoever can replace one can replace the other. The setup program is unsigned.
- The sums file must hold one line per file as `<sha256 in hex>  <file name>`. A line with `*` before the name (binary mode) is also read.
- The downloaded file is deleted when it fails the check. Between the check and the start of the exe, another process of the same user could replace it.

## Uninstall

Use Apps in Windows Settings, or run `Engine\CoCFix\unins000.exe`. `/VERYSILENT` works on the uninstaller as well.

- `dinput8.dll` and the documentation are removed.
- A `dinput8.dll.bak` is restored as `dinput8.dll` only when this installer created it (the SHA-256 of that backup is recorded in `Engine\CoCFix\bak.sha256` at install time). A backup placed there by anyone else is left alone, and the log says so.
- `cocfix.ini` and `cocfix_lighting\` hold the player's settings. A silent uninstall keeps both. An interactive uninstall asks whether to delete them.
- `cocfix.log` and the `crashes` folder are not part of the install and stay.

## Packager notes

- The setup program and the zip are produced by `build\ci.ps1` (see [BUILDING.md](BUILDING.md)). The release publishes `CoCFix-<version>-setup.exe`, `CoCFix-<version>.zip` and `SHA256SUMS.txt`, which lists both files.
- The installer's identity is the fixed AppId `{B6E4C1D2-5A7F-4E0B-9C3D-2F8A61D4E7B9}`; the uninstall entry is `HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\{B6E4C1D2-5A7F-4E0B-9C3D-2F8A61D4E7B9}_is1` (HKLM with `/ALLUSERS`).
- A deployment script should pass `/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /DIR=... /RESULTFILE=...`, treat 0 as success and read the result file on any other code.
- Only `http` addresses on 127.0.0.1 and localhost can replace the update server, and only with `/UPDATEURL=`.

## Manual install

1. Download the zip from the releases page.
2. Copy `Engine\dinput8.dll` into `Call of Cthulhu\Engine\`, next to `CoCMainWin32.exe`.
3. Start the game.

To uninstall, delete `Engine\dinput8.dll` (and, if wanted, the `cocfix*` files and the `crashes` folder).
