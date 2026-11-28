# Mod AI role mapper

**Status:** In progress — code and unit tests landed (`AIModMap`, hooks, `AIModMap.ini`, `aimodmap_*` in `test_gameengine.cpp`); manual ROTR verify still pending.  
**Ship path:** hotfix (`shipClass=hotfix` — ROTR AI broken under Reforge C++ AI with `-mod`)  
**Locked plan:** `c:\Users\ZeroTwo\.cursor\plans\mod_ai_mapper_9d460eaf.plan.md`  
**Workspace:** `E:\Dev\jzrea\Community\Generals\Vanilla-Reforge`

## Objective

Keep `runsOwnAI` on under full `-mod`. Add a **generic** `AIModMap` layer that fills empty `AISideInfo` roles (KindOf discovery + optional INI) and resolves script/team template aliases so Reforge C++ AI can drive mod armies. **ROTR 1.87 is manual verify only**, not hardcoded in C++.

## Problem

Under `modReplacesRetail()`, C++ skirmish AI stays on but `AIDataReforged.ini` is skipped, so mod sides often lack `Artillery` / `Spotter` / `BaseDefenseStructure1`. Fork reskins cover some factions; ROTR-style armies are not `ObjectReskins` of retail sides, so `ownTemplate` never maps mod unit names.

## Predicate

`GlobalData::modReplacesRetail()` — full replace `-mod` (non-empty `m_mods`, `m_modFactions` false). Bootstrap runs after mod AIData load; `-modfactions` unchanged for this hotfix.

## Key files

| Area | Path |
| --- | --- |
| Mapper API | `GeneralsMD/Code/GameEngine/Include/GameLogic/AIModMap.h` |
| Implementation | `GeneralsMD/Code/GameEngine/Source/GameLogic/AI/AIModMap.cpp` |
| Optional overrides | `GeneralsMD/Code/Data/INI/AIModMap.ini` (fork-owned) |
| Load hook | `GeneralsMD/Code/GameEngine/Source/Common/GameEngine.cpp` |
| Alias resolve | `GeneralsMD/Code/GameEngine/Source/GameLogic/AI/AIPlayer.cpp` (`ownTemplate`) |
| INI parse registry | `GeneralsMD/Code/GameEngine/Source/Common/INI/INI.cpp` |
| Mod file overlay | `GeneralsMD/Code/GameEngine/Source/Common/System/FileSystem.cpp` (`modReplacesRetail`) |
| Tests | `GeneralsMD/Code/Tests/test_gameengine.cpp` |

## MUST NOT

- Edit any file under the GLM mod library.
- Add per-mod hardcoded strings in C++ (no ROTR/Russia/ECA paths).
- Turn `runsOwnAI` off under `-mod`.
- Rewrite mod `SkirmishScripts.scb` / `AIData.ini`.
- Invent Hanpatch-specific paths or load Hanpatch for verify.
- Change original-style mod loading menu/HUD Stage 2–3 product locks.
- Commit, push, or open a PR (Order 67 only).

## Manual verify

Base **Rise of the Reds 1.87** via `-mod`, **no Hanpatch**. Skirmish on a `Maps\` map: AI opponents **build, spend, and attack** with mod units (not idle; SideInfo roles not retail-only in behavior). Check log for **AIModMap bootstrap** (sides filled, auto vs INI counts).

## Acceptance (locked)

- Unit tests green for mapper cases (auto-fill, INI override, alias, no-op without `modReplacesRetail()`).
- Manual ROTR skirmish check above passes.