# Patch reference: every address CoCFix touches

For hobbyists who want to read, port or extend the code. All addresses are **virtual addresses (VAs) in the unpacked `CoCMainWin32.exe`**, kept in one table in `src/game/addresses.h` (a unit test fails if this file and that table disagree): image base `0x400000`, no relocations. The Steam exe is wrapped in SteamStub and the GOG exe is plain, but once unpacked the two are identical except for the sites listed in [Steam vs GOG](PATCHES.md#steam-vs-gog-differences).

## How a patch is applied

1. **Check first.** Each site is compared with the expected bytes (`CheckBytes`). On a mismatch the patch is skipped and logged, never forced. A different exe build therefore loses a feature but doesn't crash.
2. **Then write.** Three tools are used (all in `src/platform/common.h`):
   - `WriteBytes(va, bytes, n)` overwrites bytes in place.
   - `Detour(va, n, hook)` replaces the first `n` bytes of a function with a jump to the hook. It returns a trampoline for calling the original. `n` must cover whole instructions and be at least 5.
   - `VTableHook(table, index, hook, &orig)` swaps one slot of a vtable.
3. **Timing.** On Steam the code is encrypted until the game starts, so the patches wait for the game's first `GetCommandLineA`/`GetVersionExA` call (its C runtime start-up). Look in `src/features/content/unlocks.cpp` (`Early`).

Check what happened in `Engine\cocfix.log`: it has one `patch:` line per site, `OK` or `FAIL`.

## Patched code

| Address | What it is | What CoCFix does | Why | Source |
|---|---|---|---|---|
| `0x4347C0` | `Camera::SetProjection(fov, aspect)`, `__thiscall`, `ret 8` | Detour (6 stolen bytes). Replaces the 4:3 aspect with the real one and applies the FOV setting. | Widescreen without a stretched picture | `game/game.cpp` |
| `0x4E1210` | `HfeGuiFontTextureImpl` textured rectangle (pixel rect + uv rect) | Detour. Remaps x so the 4:3 menu is centred (pillarbox) before the game packs it. | The game packs `x*10` into a signed 16-bit value, which overflows above 3276 px (the ultrawide inventory bug) | `features/graphics/ui2d.cpp` |
| `0x4E0A50` | Text draw: string origin plus prebuilt glyph quads | Detour. Remaps the origin and scales the glyphs. | Same pillarbox for text | `features/graphics/ui2d.cpp` |
| `0x41F5D0` | Modal dialog open (`sub esp,0x20C`) | Detour. Moves the "saving..." notice so it doesn't cover save slots. | Notice overlapped taller menus | `features/graphics/ui2d.cpp` |
| `0x4B3DB0` | `GetText(table 0x79CA38, id)`, localised string lookup | Detour. Returns the replacement strings for new ids (Speakers, Lighting, Controller Layout) and glyph-token text. | Menu rows with new labels | `features/ui/glyphtext.cpp`, `game/gametext.cpp` |
| `0x4E1560` | `BuildText`, builds one 4-vertex quad per glyph (`short x*10, y*10, u, v`) | Detour. Replaces button tokens with a placeholder, then draws the real pad glyph at Present. | Xbox/PlayStation button prompts in the game's own text | `features/ui/glyphtext.cpp` |
| `0x53F5C0` | Player speed getter (crawl, walk, run, climb) | Detour. Multiplies the result by the left stick deflection. | Analogue walking | `features/input/padgame.cpp` |
| `0x4CD870` / `0x4CD880` | Rumble setters, right and left motor (`mov ax,[esp+4]`) | Detour both. Record every rumble struct written, then send the strongest to the pad. | The Xbox rumble code is still in the PC build. Only the final `XInputSetState` was removed | `features/input/padgame.cpp` |
| `0x53E2C5` | `call 0x616F70` inside the lean routine `0x53E1F0` | Rewrites the 4-byte call displacement to the replacement function, which sets the smoother target from the stick. | Analogue lean | `features/input/padgame.cpp` |
| `0x4117EA`, `0x4117F8` (operand at +1) | Two `push` instructions in `CONTROLLEROPTIONSWIN32` (builder `0x4117C0`): text id and menu name | Point "Advanced Options" at `CONTROLLERSETUP` (name string at `0x62BF80`) and rename it "Controller Layout". | The PC build still has the Xbox layout screen (builder `0x411AE0`) but nothing opens it | `features/input/padlayout.cpp` |
| `0x412104` | Displacement of a `call` at the end of the Video Options builder (`0x411F80`, site `0x412101`, call ends at `0x412108`; it appends Back). The menu name string is at `0x62BF70` | Points it at a replacement function, which adds a Lighting row before Back. | New menu row without a new menu | `features/lighting/lighting_menu.cpp` |
| `0x62CC5C` slot 7 (`0x62CC78`) | Vtable of the Video Options menu (`0x41DA20` is the stock "open") | `VTableHook`. Reapplies the layout when the menu opens. | Keeps the extra row inside the screen | `features/lighting/lighting_menu.cpp` |
| `0x4123DB` | Displacement of a `call` at the end of the Sound Options builder (site `0x4123CE`, call ends at `0x4123DF`, name string `SOUNDOPTIONS` at `0x62BF60`) | Points it at a replacement function, which adds a Speakers (Stereo / 5.1) row. | 5.1 output choice | `features/audio/audio.cpp` |
| `0x438553` / `0x438567` / `0x43857F` | Sound system init call, its return address and the reload of the system pointer after it | Not patched, only checked, then the init import is intercepted (`0x43961C` is the import thunk). | Choose speaker mode before the game configures 3D audio | `features/audio/audio.cpp` |
| `0x4AD496` | `push "AllContentUnlocked"` | `push imm32` retargeted to `"StartWithBlackScreen"` (string at `0x6413C0`, a tag that exists and is 1). | Unlock all content without the debug menu | `features/content/unlocks.cpp` |
| `0x42A5A7` | `mov [edx],esi`, stores the decremented ammo count | `nop nop` | Infinite ammo | `features/content/unlocks.cpp` |
| `0x604DE2` | Branch in the film-effect setup | `jmp` into two code caves at `0x604E52` and `0x604F54` (`int3` padding) that zero effect type 1. | No film grain/effects (same bytes as DCoTEPatch 1.7) | `features/content/unlocks.cpp` |
| `0x6425F0` | `DCoTESettings` XML embedded as text in `.rdata` (about 19 KB) | Values edited in place in memory before the game parses it. A value must fit the old text. | Most DCoTEPatch features are just settings | `features/content/unlocks.cpp` |
| `0x41AEA0` | Load/Save (storage) menu rebuild (`sub esp,0x140`); makes one row pair per listed save and, on the Save screen, an "-- empty --" row while fewer than 6 are listed | Detour (6 stolen bytes). Records the menu and its mode (`+0x8F8`: 0 load, 1 save), sets the arbiter's rescan byte and marks the scan as this menu's. | Pick the window of saves for this menu (`SaveList=1`) | `features/content/savelist.cpp` |
| `0x4BAC20`..`0x4BAEAE` | Save-list scan of `CoCLoadSaveArbiter` (singleton `0x79CDF8`, byte `+8` asks for a rescan): `FindFirstFileA("<saves>\\*.*")`, keeps the first 6 entries, then sorts them | Not patched. Its `FindFirstFileA`/`FindNextFileA`/`FindClose` imports are hooked, and a call returning into this range is answered with the real folders that hold a save, newest first, one window at a time (6, or 5 on the Save screen). | The stock list shows the first 6 folders alphabetically, so newer saves vanish once there are more than 6 | `features/content/savelist.cpp` |
| `0x41B4E0` | Load/Save menu refresh: mounts storage, calls the rebuild, selects the first row, unmounts | Called (not patched) when PgUp/PgDn or LB/RB moves the window, while the menu with vtable `0x62C8B4` is the visible menu. | Paging through the full list | `features/content/savelist.cpp` |
| `0x4B49E0` | Opens the in-game Save screen (`INGAMESAVEGAME`), as a save point does without setting the save location | Called by the dev command `savemenu` (test builds with the command channel) after a byte check. The screen and paging work, but choosing a row saves nothing, in the stock game too: a save point sets up more first. | Testing the save list layout without walking to a save point | `features/diagnostics/devcmd.cpp` |
| `0x41B620` | Load/Save menu open (`0x41B5D0`) from its refresh call to its show call (vtable `+0x24`): it finishes the menu (`MenuFinish`, appends Back) with the floats at `+0x24C`/`+0x254`/`+0x264` set from `0x62C70C`, `0x62C708`, `0x62CA10` | Bytes verified (they hold those three addresses); the sequence is repeated (not patched) after each page refresh, since the refresh alone leaves the menu blank. | Paging through the full list | `features/content/savelist.cpp` |
| `0x469CFF`, `0x469E90`, `0x46A01F`, `0x46A19A` | Vertex build for rain drops. Steam exe: `xorps xmm0,xmm0 / movss [ebp+d],xmm0` (stores 0.0f) | Opt-in (`RainVertexFix=1`). Rewrites to `mov dword [ebp+d],0x3F800000 / nop` (stores 1.0f). `d` is `E0`, `04`, `28`, `4C` respectively. | The GOG exe stores 1.0f; the Steam one doesn't, and the drops render wrong | `game/game.cpp` |

## Read-only sites (checked, never written)

| Address | What it is | Why it is read |
|---|---|---|
| `0x4352C4`, `0x435511`, `0x5D7EF6` | `push 0x3FA9ACA5` (the 4:3-ish aspect `1.32558119f`) | Confirms the camera code is the expected build before hooking it |
| `0x457040` | `Present` wrapper (`push ebx/esi/edi; mov esi,ecx; mov ebx,[esi]`) | The exe-identity check. Nothing else is trusted until this matches |
| `0x6103A5` | `mov eax,[edi]` in the stream loader | Crash site when a file such as `..\Development\*.anm` is missing. The game treats a failed open as fatal. `platform/crash.cpp` lists recent failed file opens next to the crash |
| `0x456680`..`0x456900`, `0x464550`..`0x4645A4` | Device reset routine and the back-buffer getter it feeds (`0x46458D`) | Stock bug: after an Alt-Tab reset fails the game keeps using a released back buffer. `platform/crash.cpp` explains it in the report, and the default borderless window avoids it |

## Game data that is read or written

| Address | What it is | Use |
|---|---|---|
| `0x79F0F0` | Live key-binding table, 29 entries of 17 bytes (index, keyboard flag, code, trigger flags, GIMSG id) | The pad resolves `@USE`-style actions through whatever keys are set in Options. Weapon cycling is hard-wired to the mouse wheel (`0x4CDE30`) |
| `0x6E507C` (+ `0x6E5078`, init flag `0x6E50B0`) | Xbox controller layout choice (0 to 3), singleton made by `0x41CE80` | Read live for the stick and button layout |
| `0x6C8590`, `0x6C858C` | Menu manager (`0x6C8560`) `+0x30` current menu and `+0x2C` open dialog | Find the visible menu to refresh rows and place the saving notice; hide the menu under a Yes/No dialog |
| `0x417320`, `0x416B70` | Menu show (vtable slot 9, or the end of a slot-9 rebuild, as on the main menu): create the title (`+0x238`, text id `+0x25C`) and show the rows; menu hide (vtable slot 10): hide the rows and release the title | `features/ui/menudialog.cpp` hides the menu under a Yes/No dialog and shows it again when the dialog closes. Prologues are checked, and slot 10 of the menu must be `0x416B70` |
| `0x6B67F0` | Menu row pitch (float) | Compute how many extra rows fit |
| `0x6F4920` | Sound system owner pointer | Audio output selection |
| `0x6296A8` | Constant `1.0f` | The GOG exe loads the rain value from here |
| `0x417910`, `0x419A30`, `0x41C9D0`, `0x41C360`, `0x4197F0`, `0x417A70`, `0x41C210` | Menu-builder helpers: create a row, set its text id, add a choice, bind an int, set layout, finish, refresh | Called directly by the added rows. Each is fingerprinted by its first 8 bytes before use |
| `0x416400`, `0x416440`, `0x416750` | Menu body rect, title rect, background quads | Used by `game/native_menu_layout.cpp` to grow a menu by whole rows |
| `0x419820` | Gives a row its normalised rectangle (read when growing a menu) | Used by `game/native_menu_layout.cpp` |
| `0x41C66E` | A native row rereads its binding here on activation | Used by `features/lighting/lighting_menu.cpp` to refresh the row |

## Address ranges

| Range | Meaning |
|---|---|
| `0x401000` to `0x628000` | The exe's `.text`. The early start-up hook only reacts to calls that come from inside it |
| `0x4CC900` to `0x4CCD00`, `0x475700` to `0x475900` | Loaders that fill rumble definitions. Rumble writes from here are ignored so only live rumble drives the motors |

## Steam vs GOG differences

The exes are the same code, different packaging. These sites differ. Only the rain sites are written. The others are handled by accepting both byte patterns:

| Address | Steam | GOG | Handling |
|---|---|---|---|
| `0x40638D` | `mov [0x6C7FE0],0x80000000` (D3D present interval initialiser) | `mov [0x6C7FE0],edi` plus `nop`s | Both patterns are accepted. The interval is applied in the D3D hook instead |
| `0x4053D0` | `75` (`jne`) | `EB` (`jmp`) | Inside `0x4050C0`, the Intel-GPU vendor branch (it sets the flag at `0x6C7FEB`). GOG skips it. It is not patched |
| `0x469CFF`, `0x469E90`, `0x46A01F`, `0x46A19A` | store 0.0f | load 1.0f from `0x6296A8`, inline assert removed | `RainVertexFix` makes Steam match GOG |

## Adding a new patch

1. Find the site in a disassembler on the **unpacked** exe (for Steam, dump the process after start-up).
2. Copy 6 to 16 bytes at the site into a `static const uint8_t` array. These are your fingerprint.
3. In an `*_InstallCodeHooks()` function, `CheckBytes` first, then `Detour` / `WriteBytes`, then `Log` the result.
4. Add a row to this file.
