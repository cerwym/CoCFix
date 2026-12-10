# Building

Requirements: Visual Studio 2022 or later with the C++ tools (MSVC x86), CMake and Ninja. PowerShell 7. [Inno Setup 6](https://jrsoftware.org/isinfo.php) for the installer: `build\installer.ps1` looks for `ISCC.exe` on PATH and in the usual install folders and, when it is missing, installs it with Chocolatey (`choco install innosetup`).

    .\build\build.ps1                    # build and copy to <game>\Engine\dinput8.dll
    .\build\build.ps1 -NoDeploy -Test    # build and run the unit tests
    .\build\ci.ps1                       # build, test, build and test the installer, package into out\dist
    .\build\ci.ps1 -Stage Build          # only the DLL and unit tests (stages: Build, Package, Hash; no -Stage runs all in order)
    .\build\ci.ps1 -Stage Package -DllPath <dll>   # zip, setup exe and installer tests around the given (for example signed) DLL
    .\build\installer.ps1 -NoBuild       # only the installer, from the existing out\build\dinput8.dll
    .\build\installer.ps1 -DllPath <dll> # the installer around another DLL
    .\tests\installer\run_all.ps1 -NoBuild   # only the installer tests

Output goes to `out\build` (CMake) and `out\dist` (release zip, setup exe and checksums). The game folder for deploying and for the tests that need game files defaults to the Steam install. Pass `-GameDir <path>` or set `COC_GAME_DIR` for another one (for example GOG). Tests that need the game's files report SKIP when it isn't found.

The build is 32-bit with the static CRT. [game-harness](https://github.com/cerwym) is optional: when it sits next to this repository the dev command channel is compiled in, otherwise it is left out.

## Installer and its tests

The installer is an Inno Setup script in `installer\` (`cocfix.iss` includes `detect.iss`, `version.iss`, `guards.iss` and `update.iss`). `build\installer.ps1 [-NoBuild] [-Version X.Y.Z] [-DllPath <dll>]` compiles it into `out\dist\CoCFix-<version>-setup.exe`; `-Version` is for the tests that need an installer of another version.

`tests\installer\run_all.ps1 [-NoBuild] [-DllPath <dll>]` (`-DllPath` tests the installer built around that DLL) runs every `test_*.ps1` in its own process and stops at the first failure. The tests install into scratch folders under `%TEMP%`, never into a game folder, and run Setup only with `/VERYSILENT` or `/SILENT` (`Invoke-Setup` refuses anything else, so no test can wait on a window). The update tests talk to a fake GitHub server on 127.0.0.1 (`fake_github.ps1`); no request leaves the machine. The tests refuse to run when a CoCFix install is already registered on the machine, because they write and remove the current user's uninstall entry.

The tests build their installers (including other versions) into `out\dist`; `ci.ps1` removes everything but the current version's setup exe before it writes `SHA256SUMS.txt`. Switches and exit codes are in [INSTALLING.md](INSTALLING.md).

## Source layout

| Folder | Contents |
|---|---|
| `src/platform` | Windows/DLL plumbing: entry point, exports, config, log, crash handler, shared header |
| `src/hooks` | Hook mechanisms: byte patching, vtable/IAT hooks, Direct3D 9, DirectInput 8, file I/O |
| `src/game` | Addresses, exe identity, game text and menu structures of `CoCMainWin32.exe` |
| `src/features` | One folder per feature or fix: audio, content, diagnostics, graphics, input, lighting, ui |
| `src/generated` | Embedded data produced by `build/tools` (do not edit by hand) |
| `build/` | Build, CI and release scripts, and the generators in `build/tools` |
| `out/` | Build output (ignored by git) |

## Generated files

`src/generated/filepatch_data.inc` comes from `build/tools/genfilepatch.py` and is checked against the stock files. `build/tools/make_*.py` regenerate the embedded images and glyph atlas, and `build/tools/gamma_ps.hlsl` is the source of `gamma_shader.inc`. Dear ImGui 1.93.1 is vendored in `third_party/imgui` (only the files we compile, plus its licence).
