# Task: import + splash

Status: **pending** (blocked on foundation)  
Role: Backend Builder  
Depends: task-foundation  
Parallel: after foundation

## Objective

Add `import.rs` and `splash.rs` for Mods library import and Install_Final.bmp hero/launch install.

## MUST MATCH

- Import mod folder/archive into `Mods/<ModName>/` with GenLauncher-shaped rules (version wrap; copy Patches/Addons/Maps if present).
- Import patch/addon/map into `Mods/<SelectedMod>/{Patches|Addons|Maps}/<Name>/<Version>/`.
- Hero: load BMP via `image`; mod version `Install_Final.bmp` else game-dir; cache path for texture handoff.
- On Launch helpers: backup vanilla once to `Install_Final.bmp.vanilla.bak`; copy resolved splash to game dir; Vanilla restore from bak when present.

## MUST NOT

- Signature / hash verify on catalog downloads (catalog install itself is in-scope for ADD MOD!).
- Change UI pages (app wiring only if needed to compile).
- Commit/push.

## Owned files

- `Tools/GameLauncher/src/import.rs` (new)
- `Tools/GameLauncher/src/splash.rs` (new)
- `Tools/GameLauncher/src/main.rs` (mod declarations)
- Tests in those modules with tempfile

## Ordered steps

1. Implement import helpers + tempdir unit tests (structure only — Auto runs tests).
2. Implement splash resolve/backup/restore/copy + unit tests with tiny BMP fixture if needed.
3. Export clean API for UI launch path.

## Handoff

API signatures + test names added.
