# Mod AI role mapper

**Status:** Code + unit tests + Release rebuild done (`aimodmap`: 6 tests / 51 checks); manual ROTR verify still pending.  
**Ship path:** hotfix (`shipClass=hotfix` — mod AI broken under Reforge C++ AI when `PlayerTemplate.Side` ≠ object `Side`)  
**Locked plan:** `c:\Users\ZeroTwo\.cursor\plans\aimodmap_army_sides_84fef2e7.plan.md`  
**Workspace:** `E:\Dev\jzrea\Community\Generals\Vanilla-Reforge`

## Objective

Keep `runsOwnAI` on under full `-mod`. Add a **generic** `AIModMap` layer that fills empty `AISideInfo` roles (KindOf discovery + optional INI), discovers **army object sides** when the playable `PlayerTemplate.Side` differs from buildable object `Side`, and resolves script/team template aliases so Reforge C++ AI can drive mod armies. **ROTR 1.87 Russia/ECA are manual verify only**, not hardcoded in C++ or test fixtures.

## Problem

Under `modReplacesRetail()`, C++ skirmish AI stays on but `AIDataReforged.ini` is skipped, so mod sides often lack `Artillery` / `Spotter` / `BaseDefenseStructure1`. Fork reskins cover some factions; many mod armies are not retail `ObjectReskins`, so `ownTemplate` never maps mod unit names.

A second class of failures appears when a mod registers a playable `PlayerTemplate` under one **Side** string (often a retail general alias for slots/maps) while its `StartingBuilding` and units use a **different** army **Side**. Vanilla assumptions (`pt->getSide()` only) then treat the faction’s own dozers and buildings as foreign, skip KindOf autofill for the real army side, and leave doctrine rosters empty. **Product code and unit tests use only generic synthetic names** (e.g. `AliasGeneral` / `RealArmy`); real mod faction names are not fixtures.

## Army-side discovery

At `AIModMap::bootstrap()` under `modReplacesRetail()`, for each playable `PlayerTemplate` the mapper caches army object sides: the PT `Side`, the `StartingBuilding` template’s owning side, and owning sides of templates already listed on that side’s `AISideInfo`. KindOf autofill and `isNativeSideForPlayerSide` use that set so AI treats objects on the army side as native for the PT.

## Predicate

`GlobalData::modReplacesRetail()` — full replace `-mod` (non-empty `m_mods`, `m_modFactions` false). Bootstrap runs after mod AIData load; `-modfactions` unchanged for this hotfix.

## Key files

| Area | Path |
| --- | --- |
| Mapper API | `GeneralsMD/Code/GameEngine/Include/GameLogic/AIModMap.h` |
| Implementation | `GeneralsMD/Code/GameEngine/Source/GameLogic/AI/AIModMap.cpp` |
| Optional overrides | `GeneralsMD/Code/Data/INI/AIModMap.ini` (fork-owned) |
| Load hook | `GeneralsMD/Code/GameEngine/Source/Common/GameEngine.cpp` |
| Native-side / alias resolve | `GeneralsMD/Code/GameEngine/Source/GameLogic/AI/AIPlayer.cpp` |
| INI parse registry | `GeneralsMD/Code/GameEngine/Source/Common/INI/INI.cpp` |
| Mod file overlay | `GeneralsMD/Code/GameEngine/Source/Common/System/FileSystem.cpp` (`modReplacesRetail`) |
| Tests | `GeneralsMD/Code/Tests/test_gameengine.cpp` (`aimodmap_*`) |

## MUST NOT

- Edit any file under the GLM mod library.
- Add per-mod hardcoded strings in C++ or test fixtures (no ROTR/Russia/ECA/Europe/AmericaLaserGeneral paths in product or tests).
- Turn `runsOwnAI` off under `-mod`.
- Rewrite mod `SkirmishScripts.scb` / `AIData.ini`.
- Invent Hanpatch-specific paths or load Hanpatch for verify.
- Change original-style mod loading menu/HUD Stage 2–3 product locks.
- Commit, push, or open a PR (Order 67 only).

## Manual verify

Base **Rise of the Reds 1.87** via `-mod`, **no Hanpatch**. Skirmish on a `Maps\` map: AI opponents that use **aliased PT Side ≠ object Side** (Russia / ECA pattern) **build, spend, and attack** with mod units (not idle; own dozers not treated as foreign). Check log for **AIModMap bootstrap** (sides filled, roles auto-filled where KindOf can discover them).

## Acceptance (locked)

- Unit tests green: existing `aimodmap_bootstrap_autofills_roles_under_mod_replace`, `aimodmap_ini_override_wins_over_autofill`, `aimodmap_resolve_template_applies_side_alias`, `aimodmap_bootstrap_noop_without_mod_replace`, plus `aimodmap_bootstrap_fills_when_object_side_differs_from_pt_side` and `aimodmap_is_native_side_for_army_object_side`.
- Manual ROTR skirmish check above passes.