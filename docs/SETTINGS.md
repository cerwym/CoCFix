# CoCFix settings

Everything in the in-game settings window (default key F10) and the Options screens takes effect at once. The one
exception is the audio speaker mode (Options > Game Options > Speakers, `[Audio] Surround`), which needs a
restart because the sound system is created at start-up.

The rest live only in `Engine\cocfix.ini`. They are read when the game starts and need a restart after
editing. CoCFix writes the file on first run with a one-line comment for every key. Defaults are shown
in brackets. If you delete a key it returns to its default.

## General and frame limiter

- `[General] PanelKey` (`0x79`, F10): virtual-key code that opens the panel.
- `[General] FpsOverlay` (off): a small FPS counter while the settings window is closed.
- `[General] ShowPacing` (off): frame-time graph under the FPS counter.
- `[General] ShowLog` (off): show the log on screen; click-through while the settings window is closed.
- `[FrameLimiter] Enabled` (on), `TargetFPS` (60): the engine is unstable above 60 fps (scripted crashes, softlocks), so keep 60 unless you are testing.

## Display (`[Display]`, restart)

- `Resolution` (`desktop`): `desktop`, `game` (keep the launcher's choice) or `WxH`. Written into the game's own settings before it starts.
- `RefreshRate` (`desktop`): `desktop`, `game`, `max` or a number of Hz. Only used in exclusive fullscreen, which CoCFix no longer offers, so it has no effect now.
- `VSync` (`0`): `0` off (the game's default), `1` on, `-1` leave as the game sets it. In the borderless window Windows composes every frame anyway, so this rarely matters.

## Widescreen (`[Widescreen]`)

- `AspectFix` (on): replace the game's hard-coded 4:3 camera aspect with the real one (Hor+).
- `FovScale` (`1.0`): multiplier on the vertical field of view.
- `UiPillarbox` (on): draw menus, HUD, inventory and text in a centred 4:3 area instead of stretching them.
- `PillarboxVideos` (on): show the 4:3 videos with black bars.
- `CursorScale` (`0`): size of the menu mouse cursor. `0` = automatic (the game draws a fixed 32 px cursor, so it grows with the resolution above 720p), `1` = the game's size, `2` = double. It grows from the tip.

## Graphics (`[Graphics]`)

- `Anisotropy` (`16`): anisotropic filtering level (`0` = the game's own filtering, otherwise 2, 4, 8 or 16).
- `Msaa` (`0`, restart): antialiasing samples. `0` = the game's own setting (its launcher, at most 4x), otherwise 2, 4 or 8. It cannot change while playing: inside a level the game's own device reset fails, although it works at the menus. For the same reason the resolution cannot change live.
- `BrightnessCurve` (`PC`): what the Brightness slider's notches look like. `PC`, `Xbox` (darker at the same notch) or `Custom` (edit it in the F10 developer tools under Lighting).
- `BrightnessProfile`: the curve file under `Engine\cocfix_brightness` that Custom uses.
- `MenuBackground` (on): the Xbox version's painted menu background behind the main menu and option screens.

## Lighting (`[Lighting]`)

- `Mode` (`Xbox`): `PC` (the Steam shaders), `Xbox` or `Custom`. Also in the game under Options > Video > Lighting.
- `CustomProfile`: the profile folder under `Engine\cocfix_lighting` that Custom uses.
- `PanelKey` (`0`): virtual-key code that opens the Lighting window directly (`0` = none; it is also in the F10 developer tools).

## Audio (`[Audio]`)

- `Surround` (`0`): `0` stereo, `1` 5.1. Only choose 5.1 with real surround speakers: on stereo speakers or headphones some NPC voice lines go missing and loud sounds crackle.

## Gamepad (`[Gamepad]`)

- `Enabled` (on), `Deadzone` (`0.24`), `LookSpeed` (`1.0`), `LookCurve` (`1.8`, 1 = linear), `InvertY` (off), `TriggerPoint` (`0.35`): stick and trigger tuning.
- `AnalogMove` (on): the left stick sets the walking speed through the game's own Xbox curve.
- `Rumble` (on), `RumbleStrength` (`1.0`, 0 to 2): vibration from the game's own rumble events.
- `MenuPrompts` (on): the Xbox "Move / Select" bar on the menus while a controller is in use.
- `Glyphs` (`0`): button prompts follow the device used last (`0`), always keyboard (`1`) or always controller (`2`).
- `Layout` (`0`): Xbox controller layout (also in Options > Controller Options > Controller Layout): `0` Cthulhu Type 1, `1` Alternate Type 1, `2` Cthulhu Type 2, `3` Alternate Type 2.
- `A`, `B`, `X`, `Y`, `LB`, `RB`, `LT`, `RT`, `Back`, `Start`, `LS`, `RS`, `DPadUp`, `DPadDown`, `DPadLeft`, `DPadRight`, `StickUp`, `StickDown`, `StickLeft`, `StickRight`, `StickRun`: what each button does. A value is one or more of `@ACTION` (whatever key the game binds to that action: `FORWARD BACKWARD STRAFELEFT STRAFERIGHT USE CROUCH JUMP AIM FIRE RELOAD INVENTORY QUICKHEAL SKIP SNEAK LEANLEFT LEANRIGHT LOOKSTRAFE HIDEWEAPON PREVWEAPON NEXTWEAPON WEAPON1` to `WEAPON8`, or `LEANMODE`) and key names (`SPACE`, `E`, `RETURN`, `ESCAPE`, `MOUSE1`, `WHEELUP`, ...), joined with `+`. A leading `~` makes the button a toggle. An empty value = unused.

## Cheats and patches (`[Unlocks]`)

These reproduce the DCoTEPatch 1.7 features. Each is applied once, at game start.

- `DebugMenu`: the F1 debug menu (W/X and Enter to move and choose).
- `DevConsole`: leave "release mode" so the developer console works.
- `GodMode`, `StartInFlyMode`, `ReachArm`, `PickStartMap`, `InfiniteAmmo`, `GiveAllWeapons`: the cheat of that name.
- `SkipIntroVideos`, `AllowLegalSkip` (on): skip the start-up videos, or only let the 15-second legal screen be skipped.
- `UnlockAllContent`, `UnlockDifficulty`, `UnlockCinematics`: unlock the bonus content, difficulty levels and cinematics.
- `NoFilmEffects`: no film grain or letterbox in cutscenes.
- `ExtendedEndMovie`: always show the extended end movie.
- `DoubleEscapeTime`: double the timers of the air-filled tunnel sections.

All are off unless marked. They do not apply to a game patched by DCoTEPatch.

## Fixes (`[Fixes]`)

- `BlueLightShader` (on), `SkyboxShader` (on): Guzz's shader fixes for the sorcerer "blue light" fight and the skydome. A GOG install already carries them, so they report "already patched".
- `BlueLightScript` (off): an older workaround for the same sorcerer bug (treat the sorcerers as killed). Leave off if the shader fix works.
- `RainVertexFix` (off): sets a vertex field the rain and particle quads leave at 0 to 1.0, as the GOG release does. Intended for AMD graphics cards where rain looks wrong; not yet tested on one.
- `DialogHidesMenu` (on): Yes/No questions such as "Are you sure you want to exit the game?" hide the menu behind them, so only the question and its answers show. B answers "No" on a controller.
- `SaveList` (on): the Load and Save menus list every save, newest first, a window at a time. PgUp/PgDn (LB/RB on a controller) show more. Folders without a save file are left out, and the Save screen always offers a new save.

## Game settings (`[GameSettings]`)

Overrides any value of the game's embedded settings XML. Use `Tag=value`, or `Tag#2=value` for the second occurrence. For example `MoveSpeedWalk=420`, `FieldOfVision=60`, `MaximumBandages=20`.

## Crash handling (`[Crash]`)

- `Handler` (on): on a crash, restore the desktop and write `Engine\crashes\crash-*.txt`.
- `Minidump` (on): also write a small `.dmp` file next to the report.
- `ShowMessage` (on): show a message box after a crash.
- `SingleCore` (off): run the game on one CPU core (also a checkbox in the settings window, applied at once). An old community workaround for early-game crashes; it can cost frame rate in busy scenes, so only try it if crashes repeat with the 60 fps limiter on.

## Diagnostics (`[Dev]`)

Not for normal play.

- `DevCommands`: run commands from `Engine\cocfix_cmd.txt` (automated testing).
- `ReturnFocus`: give keyboard focus back to the window that had it before the game started.
- `MemWatchMs` (`2000`): address-space sample period for the crash report and panel; `0` = off.
- `FrameTrace`: write each frame's timing split to `cocfix_frames.csv`.
- `AudioTrace`: log every FMOD sound load (with file name), play and stop to `cocfix.log`. Chatty.
- `StartupTrace`: log file opens, loads and long waits during the first minute.
