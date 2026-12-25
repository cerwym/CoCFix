# Libraries

## In the game (`CoCMainWin32.exe`, 2006 retail build)

The imports below were read from the exe's import table. The engine's own GUI layer is called `HfeGui` in the code (a Headfirst Productions in-house library, statically linked, so it has no DLL).

| Library | Used for | Why it matters to CoCFix |
|---|---|---|
| `d3d9.dll` | Direct3D 9 rendering | Device and swap-chain methods are hooked (`Present`, `Reset`, `SetGammaRamp`, state setters) |
| `d3dx9_28.dll` | D3DX helpers, shipped in `Engine\` | The lighting feature loads the same DLL to compile shaders, so the game's own compiler is used |
| `dinput8.dll` | DirectInput 8 keyboard and mouse | This is the DLL that CoCFix replaces: its exports are forwarded to the system copy and the devices are hooked |
| `fmodex.dll` | FMOD Ex sound engine, shipped in `Engine\` | The 5.1 / stereo choice is made through its speaker-mode and output settings before the game configures 3D audio |
| `winmm.dll` | Timers, multimedia | Frame limiter timer resolution |
| `kernel32`, `user32`, `advapi32`, `shell32`, `shlwapi`, `ole32`, `version` | Windows | File, window and registry access. `kernel32` file functions are hooked through the import table |
| SteamStub 2.1 (Steam exe only) | DRM wrapper in the `.bind` section | Code is encrypted until start-up, so patches wait for the game's first CRT call |

`gdiplus.dll` also sits in `Engine\` but is not imported by the main exe, so nothing depends on it. The exe does not import any controller library, so CoCFix brings its own (SDL3).

## In CoCFix

| Library | Used for |
|---|---|
| [Dear ImGui](https://github.com/ocornut/imgui) 1.93.1 (MIT), vendored in `third_party/imgui` | The F10 panel and controller glyph overlay (Win32 and DX9 backends) |
| [SDL3](https://libsdl.org) 3.4.22 (zlib), built from source and linked into `dinput8.dll` (`cmake/sdl3.cmake`) | Controller input and rumble |
| `dbghelp.dll` (loaded at run time) | Minidumps in crash reports |
| `d3dx9_28.dll` (the game's own) | Shader compilation for the lighting feature |
| MSVC static CRT | The DLL has no runtime dependency, which matters under Proton |
| [git-cliff](https://git-cliff.org) | Release notes and version bumps (build time only) |
