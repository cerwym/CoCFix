# CoCFix

A drop-in fix for **Call of Cthulhu: Dark Corners of the Earth** (Steam and GOG). It is a
`dinput8.dll` proxy that patches the game in memory. No game file is modified, so it works on
a stock install.

Version **1.1.0**.

## What you get

- **Widescreen and high resolution.** The real aspect ratio (Hor+, so ultrawide shows more, not
  a stretched image), your desktop resolution and refresh rate, a borderless window. Menus, HUD,
  inventory, text and videos are drawn in a centred 4:3 area; the 3D world fills the screen. The
  inventory bug above 3276 px is gone, and the mouse cursor scales with the resolution.
- **Frame limiter.** 60 fps by default; the engine misbehaves above that.
- **Graphics.** Anisotropic filtering (16x by default), MSAA up to 8x, the game's Brightness
  slider working in the borderless window (with the PC, Xbox or your own brightness curve), and the
  Xbox version's painted menu background.
- **Lighting.** Under Options > Video > Lighting, switch between **PC** (the original shaders), **Xbox**
  (the console look, default) and **Custom** (your own profile). The choice applies immediately.
- **Audio.** Stereo (default) or 5.1 under Options > Game Options > Speakers.
- **Controller.** Xbox, PlayStation, Switch, Steam and other controllers (through SDL3): analogue movement, rumble,
  lean mode, the Xbox controller layouts, and button prompts that follow the device you used last.
- **Crash reports.** A crash handler that restores the desktop and writes a readable report.
- **Cheats and fixes from DCoTEPatch.** Debug menu, god mode, unlocks, the blue-light and skybox
  shader fixes and more, applied in memory instead of editing your files.

## Install

**Installer (recommended).** Download `CoCFix-<version>-setup.exe` from the
[latest release](https://github.com/cerwym/CoCFix/releases/latest) and run it. It finds the Steam
or GOG install, keeps another mod's `dinput8.dll` as a backup, and adds an uninstaller under
Apps in Windows Settings. The installer is not code-signed, so SmartScreen may ask for
confirmation. Silent install, exit codes and update check: [docs/INSTALLING.md](docs/INSTALLING.md).

**Zip.** Download `CoCFix-<version>.zip` from the same page, copy `Engine\dinput8.dll` into
`Call of Cthulhu\Engine\`, next to `CoCMainWin32.exe`, and start the game.

On first run CoCFix writes `Engine\cocfix.ini` with commented defaults and logs to
`Engine\cocfix.log`. The installer's uninstaller removes the DLL and keeps `cocfix.ini` in silent
mode (interactive mode asks). After a zip install, delete `Engine\dinput8.dll` (and, if you like,
`cocfix*` files and the `crashes` folder).

**GOG:** the same file goes into the GOG `Engine\` folder. CoCFix recognises the GOG exe
automatically (the log says `retail 2006 build (GOG)`). The GOG data files already carry the
shader fixes, so those two options report "already patched".

**DCoTEPatch:** CoCFix replaces it and cannot be combined with a game it has patched. If CoCFix
finds DCoTEPatch's backup files (`*.original.*`) it shows a message and switches its code patches
off. To fix it, run DCoTEPatch and press **Restore original files**.

**Steam Deck / Linux (untested):** Proton prefers its own dinput8, so set the launch option

    WINEDLLOVERRIDES="dinput8=n,b" %command%

and pick a gamepad layout in Steam Input, not a keyboard one.

## Settings

Settings live in the game's Options screens and in `Engine\cocfix.ini`, which is read when the
game starts. Every setting, its default and what it does is listed in [docs/SETTINGS.md](docs/SETTINGS.md).

Install and uninstall options: [docs/INSTALLING.md](docs/INSTALLING.md).

For developers: [docs/BUILDING.md](docs/BUILDING.md), [docs/PATCHES.md](docs/PATCHES.md) (every patched
address) and [docs/LIBRARIES.md](docs/LIBRARIES.md).

## Notes

**Audio.** Only choose 5.1 with real surround speakers. On stereo speakers or headphones some NPC
voice lines go missing and loud effects such as gunshots crackle. This happens even when Windows
reports the device as 7.1, so CoCFix cannot detect it. The mode applies after a restart. If FMOD
cannot start a six-channel mix, CoCFix falls back to stereo and logs it.

**Controller.** Defaults follow the Xbox version's Controller Configuration 1; every button is
remappable in `[Gamepad]` in the ini. `@ACTION` presses whatever key the game has bound
to that action, so rebinding in Options > Controls moves the pad with it.

| Pad | Default |
|---|---|
| Left stick | move / strafe, speed follows the tilt |
| Right stick | look |
| A | use / open (and Enter in menus) |
| B / X / Y | crouch / jump / reload |
| LB / RB | quick heal / inventory |
| LT / RT | aim / fire |
| Back / Start | skip / pause menu |
| Left stick click | lean mode (tilt leans instead of strafing; click again to turn off) |
| Right stick click | sneak (toggle) |
| D-pad up / down | ready / lower weapon |
| D-pad left / right | previous / next weapon |

Options > Controller Options > Controller Layout switches between the Xbox layouts (Cthulhu Type 1
or 2, Alternate Type 1 or 2).

**Alt-Tab.** Exclusive fullscreen is not offered. In it the game crashes on Alt-Tab (its own device
reset fails and it keeps using the released back buffer). The borderless window avoids this.

**Memory.** The game is a 32-bit program without large-address-aware support, so the game,
Direct3D, the driver and overlays share 2 GB. CoCFix logs the address-space use and includes it in
crash reports.

**Crashes.** A crash writes `Engine\crashes\crash-<time>.txt` (exception, registers, the last log
lines, the last files the game failed to open and a small minidump) and a message. Attach it to a
bug report. `[Crash] SingleCore` is the community's old "run on one core" workaround; it is off by
default and rarely needed with the frame limiter on.

**Slow first screen.** The first screen is a 15-second legal video the game marks as unskippable.
`AllowLegalSkip` (on by default) lets you skip it; `SkipIntroVideos` skips every intro video.

## How it works

The game imports `DirectInput8Create`; Windows searches the exe folder first, so CoCFix loads and
forwards every export to the system `dinput8.dll`. It then hooks Direct3D 9 and DirectInput 8 and
patches the exe's code in memory once the SteamStub (Steam) has decrypted it. Every patch site is
compared with the expected bytes first; on a mismatch that feature is skipped and logged.

## Settings window

Press **F10** in game. The tabs are Display (frame rate, widescreen, on-screen frame rate, frame
pacing graph and log), Graphics and Controller. Changes apply at once; **Save** keeps them in
`cocfix.ini`. The log can be shown on screen while playing.

**Developer tools** (a checkbox at the bottom) opens a window with the patch status, the lighting
editor, brightness curve editor and live camera and controller readings. In the lighting editor a
custom profile starts from PC, Xbox or the current look: parameters, transforms and shader
assembly/HLSL can be edited. Profiles are saved under `Engine\cocfix_lighting\<name>\`.

## Reporting a bug

Use **F10 > Report a bug**, or the [bug report form](https://github.com/cerwym/CoCFix/issues/new?template=bug_report.yml).
Attach `Engine\cocfix.log`. After a crash, attach the newest file in `Engine\crashes` as well.
**F10 > Open log folder** opens the right place.

## Current limitations

- In the inventory the 3D character and the heartbeat line sit outside the GUI layer, so they are
  placed for the full width, slightly right of the 4:3 page.
- Controller glyphs are added to English text only; tips that do not name a control keep the PC
  wording.
- Resolution, refresh rate, vsync and MSAA cannot change while playing (the game cannot reset its
  device inside a level); they are read at start.
