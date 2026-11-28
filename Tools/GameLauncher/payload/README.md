# Launcher payload

This folder is the Reforged install set the Game Launcher compares against the chosen game directory and copies when you press **Patch**.

It is not committed as binaries. Stage files here (or beside a built `game-launcher.exe` as `payload/`) before Patch works.

## What to put here

Same tree as the engine’s “launcher payload” / Windows post-build overlay (see `GeneralsMD/Code/Tools/stage-overlay.sh` and `generals` `POST_BUILD` in `GeneralsMD/Code/CMakeLists.txt`):

From **`GeneralsMD/Code/Data/`** (not Scenarios or Cinema):

- `Data/INI/`
- `Data/Patch.str`
- `Data/Cursors/`
- `Data/Audio/`
- `Data/Scripts/`
- `Data/Turkish/`, `Data/German/`, `Data/Ukrainian/`, `Data/Russian/`, `Data/French/`
- `Install_Final.bmp` (at payload root)
- `Art/Textures/`
- `Art/W3D/`
- `Window/`

From **`GeneralsMD/Run/`** after a Windows build:

- `generals.exe`
- FFmpeg DLLs (`avcodec-62.dll`, `avformat-62.dll`, `avutil-60.dll`, `swresample-6.dll`, `swscale-9.dll`)
- `dx11shaders.shipped` when present
- `Reforged*.big` when present

Keep relative paths identical to the game install (e.g. `Data/INI/...`, not nested under an extra folder).

## How the launcher uses it

1. Resolve `payload/` next to the running exe, else this crate folder (`Tools/GameLauncher/payload`), when it contains install files (this README alone does not count).
2. If that folder is empty, fall back to `GeneralsMD/Code/Data` + `GeneralsMD/Run` binaries from the repo (same set as above).
3. **Patched** when every install file exists in the game directory with the same size and SHA-256.
4. **Patch** copies those files into the game directory, backing up replaced retail files once under `ZHReforged-Uninstall/`. Status text is shown on Home while the copy runs.
