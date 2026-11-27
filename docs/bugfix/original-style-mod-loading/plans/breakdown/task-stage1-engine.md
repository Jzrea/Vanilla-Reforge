# Task: stage1-engine

**Role:** Builder (C++ GameEngine)  
**Status:** done (unit tests green; manual ROTR checkpoint pending after generals build)  
**Depends:** none (cleanup is parallel)  
**Blocks:** stage2, stage3, docs  
**Complexity:** L

## Objective

Stage 1 checkpoint: with base ROTR 1.87 via `-mod` (no `-modpatch`), the mod's armies, units, text, audio, AI, maps and shell map replace retail/fork data while Reforged menus/HUD remain for now. `-modfactions` stays opt-in for the old beside-retail mode.

## Locked plan path

`c:\Users\ZeroTwo\.cursor\plans\fix_rotr_army_list_55361592.plan.md`

## MUST MATCH (verbatim from locked plan)

- "Add `-modfactions` to the params table; `m_modFactions` is true only when the switch is given and a full `-mod` is present. `foldModPatches()` runs only then."
- "Read `-mod`, `-modpatch` and `-modfactions` and call `loadMods()` before `GameData.ini` is parsed: construct `GlobalData`, run a mods-only pass over `argv`, then run the existing `initSubsystem(TheWritableGlobalData, ...)`. The later `parseCommandLine` skips those switches."
- "`isMapPath` exclusions (ArchiveFileSystem lines 384 and 888, FileSystem lines 942 and 960) apply only under `-modfactions`."
- "The \"fork `Reforged*.big` back over the mods\" pass in `loadMods()` runs only under `-modfactions`."
- "In `modLooseFile`, the fork-owned win (`isForkOwnedPath`) applies only under `-modfactions`. Interface paths (`isForkUIPath`, `isOurUITexture`) stay held until stages 2 and 3."
- "Not loaded when `modReplacesRetail()`: Science, Multiplayer, Rank, PlayerTemplate, FXList, Weapon, ObjectCreationList, SpecialPower, Balance, Fixes, Talents, Apocalypse, Upgrade, AIData, CommandSet and Skins `*Reforged.ini`. One log line says so."
- "Still loaded (engine features, not gameplay): ParticleSystem, Speech, Video and Campaign `*Reforged.ini`. ControlBarScheme and ControlBarPro stay until stage 3."
- "A fork name that is now missing is tolerated in C++; it is never re-supplied from a fork INI."
- "Direct Strike and Apocalypse entries are disabled while a mod is loaded"
- "`FactionPickerAttach` … returns at once, so the army box is EA's dropdown"
- "A single predicate carries the rule: `GlobalData::modReplacesRetail()`, true when `m_mods` is non-empty and `m_modFactions` is false."
- "`modfactions_*` tests keep passing with `m_modFactions = TRUE`."
- "New: a full `-mod` without the switch leaves `m_modFactions` false; a mod archive's `Maps\` file is in the merged tree; a mod's copy of a fork-owned data path wins; `-modfactions` restores each old rule."

## MUST NOT

- Touch any file under the GLM mod library.
- Change Stage 2 menu file precedence or Stage 3 HUD (leave `isForkUIPath` / ControlBarPro as today for Stage 1).
- Force `m_modFactions = TRUE` for every full `-mod`.
- Load the listed gameplay `*Reforged.ini` overlays when `modReplacesRetail()`.
- Commit, push, or open a PR.
- Invent Hanpatch-specific or ROTR-specific code paths.

## Owned files / modules

- `GeneralsMD/Code/GameEngine/Include/Common/GlobalData.h` (+ `.cpp` if needed for `modReplacesRetail`)
- `GeneralsMD/Code/GameEngine/Source/Common/CommandLine.cpp`
- `GeneralsMD/Code/GameEngine/Source/Common/GameEngine.cpp`
- `GeneralsMD/Code/GameEngine/Source/Common/System/ArchiveFileSystem.cpp`
- `GeneralsMD/Code/GameEngine/Source/Common/System/FileSystem.cpp`
- `GeneralsMD/Code/GameEngine/Source/Common/System/CommandStore.cpp`
- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/GUICallbacks/Menus/MainMenu.cpp`
- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/GUICallbacks/Menus/PopupHostGame.cpp` (if host-mode DS/Apoc)
- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/GUICallbacks/Menus/LanGameOptionsMenu.cpp` (if host-mode DS/Apoc)
- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/FactionPicker.cpp`
- `GeneralsMD/Code/Tests/test_gameengine.cpp` (new Stage 1 tests + keep `modfactions_*`)
- Related headers only as required for the above

## Ordered implementation steps

1. Add `GlobalData::modReplacesRetail()` (inline or cpp) = `!m_mods.empty() && !m_modFactions`. Update `m_modFactions` comment: opt-in via `-modfactions`.
2. `CommandLine.cpp`: add `parseModFactions` + `{ "-modfactions", parseModFactions }`. Change post-parse logic so `m_modFactions` is true only when that switch was set **and** a full (non-patch) `-mod` exists. Call `foldModPatches()` only then. Default full `-mod` → merged overlay (`m_modFactions` false).
3. Early mod load: before `initSubsystem(TheWritableGlobalData, … GameData.ini)`, construct GlobalData / ensure writable globals exist, parse only `-mod`/`-modpatch`/`-modfactions`, call `TheArchiveFileSystem->loadMods()` (and fold if needed), then let the normal GameData.ini load see mod files. Make the later full `parseCommandLine` skip re-applying those three switches / not double-`loadMods`.
4. `ArchiveFileSystem::addToTree` / listing: skip `isMapPath` drop unless `m_modFactions`. Skip "fork Reforged*.big back over the mods" unless `m_modFactions`.
5. `FileSystem::modLooseFile` / `getFileListInDirectory`: `isForkOwnedPath` win only under `m_modFactions`; keep `isForkUIPath`/`isOurUITexture` held for Stage 1. Map path exclusions only under `m_modFactions`.
6. `GameEngine.cpp` + `CommandStore.cpp`: gate the listed gameplay `*Reforged.ini` loads with `!modReplacesRetail()`; log once when skipped. Keep ParticleSystem/Speech/Video/Campaign/ControlBarScheme/ControlBarPro loads.
7. Ensure missing fork object/science names are tolerated (existing skip paths); do not reintroduce fork INI to fill them when a mod is loaded.
8. Disable Direct Strike / Apocalypse UI entry while any mod is loaded (`m_mods` non-empty or `modReplacesRetail()` — prefer plan: while a mod is loaded). Rail buttons in MainMenu; host-mode in PopupHostGame / LanGameOptionsMenu.
9. `FactionPickerAttach`: if `modReplacesRetail()`, return immediately (EA dropdown only).
10. Write/update unit tests in `test_gameengine.cpp` per locked plan (do not run them — name the exact test filter for Auto).
11. Handoff with lock↔diff citations. Leave docs status in progress.

## Acceptance-to-proof matrix (Stage 1)

| Outcome | Success | Rejection | Proof |
| --- | --- | --- | --- |
| Full `-mod` without switch | `m_modFactions == FALSE` | Forced TRUE | unit test |
| `-modfactions` + full `-mod` | `m_modFactions == TRUE`, fold patches | Silent ignore of switch | unit test |
| Mod Maps in merged tree | map path present when not modFactions | "the maps are ours" for default -mod | unit test + log on manual |
| Fork-owned data path | mod copy wins when `modReplacesRetail` | fork always wins | unit test |
| Gameplay overlays skipped | listed Reforged.ini not loaded | Balance/Fixes still load | code gate + log |
| FactionPicker | attach no-ops under modReplacesRetail | picker still groups M1~ | code |
| DS/Apoc off with mod | buttons/host modes disabled | entries still enterable | code |
| Existing modfactions_* | still pass with flag TRUE | regressions | Auto test run |

## Scoped check (for Auto runner — do not run yourself)

Name the exact Catch/test binary invocation used by this repo for `test_gameengine` filters covering `modfactions_*` and the new Stage 1 tests. Prefer the project's existing test target if documented in CMake/README.

## Out of scope

- Stage 2 MainMenuClassic / menu path split
- Stage 3 Control Bar Pro off / EA bar restore
- README/CHANGELOG reword (docs task)
- Manual ROTR launch (verifier after build)
- ModManager changes
- GLM files

## Decision boundary

If early GameData load cannot be done without a choice not in the plan (e.g. ArchiveFileSystem not ready): STOP blocked with Questions. Do not invent a second design.

## Handoff required

- status: complete | blocked | handoff
- LOCK/PROOF pairs for each MUST MATCH bullet
- Solutions already tried (if blocked)
- Exact Auto test command to run
- Proposed commit message (do not commit)
