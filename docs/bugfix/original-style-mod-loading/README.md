# Original-style mod loading

**Status:** Stages 1–3 landed; Stage 2 remediaed — mod menus again under `modReplacesRetail()`; Stage 2 lobby remediae v2 — Classic skirmish room flow restored under `-mod` with donor-themed gadget styling from the active mod menu (no fixed palette), shared two-column rules layout, and Classic decorative room strokes **skipped** under `-mod`; Stage 3 remediaed — **fork Control Bar Pro stays under full `-mod`** (same as non-mod); wide-grid overlap fixed via **utility column shift** when `growSideways` widens the command plate; pause `dressQuitMenu` and EXIT **`MessageBoxDress`** fork shell skipped under `-mod` so mod quit art shows. Tree dirty (no Order 67).  
**Ship path:** hotfix  
**Locked plan (engine):** `c:\Users\ZeroTwo\.cursor\plans\fix_rotr_army_list_55361592.plan.md`  
**Remediae plan (Pro overlap + lobby strokes + EXIT dress):** `c:\Users\ZeroTwo\.cursor\plans\fix_pro_hud_overlap_9c99ea03.plan.md`  
**Workspace:** `E:\Dev\jzrea\Community\Generals\Vanilla-Reforge` (fork)  
**Branch:** `restore-mod-support`

## Objective

Make `-mod` load mod data the way original Zero Hour does: the mod's files replace the game's for armies, maps, shell map, and menu chrome while preserving fork **Control Bar Pro** in-game HUD for both mod and non-mod runs. **Locked product split:** mod **MainMenu + shell map** under full `-mod`; fork **Pro HUD** under **both** `-mod` and non-mod; pause/EXIT quit chrome from the mod where fork `UIStyle` dress would paint over it (`dressQuitMenu`, `MessageBoxDress` early-out under `-mod` only); **Stage 1 data unchanged**. Test with base Rise of the Reds 1.87 only (no Hanpatch). Never touch mod library files.

## Locked decisions (user)

- Issue is in the game, not the mods.
- Do not touch mod files.
- Hanpatch is an add-on; do not load it for now.
- Goal: load any mods like the original for data; ROTR is the test mod.
- Interface: **mod menus** under `modReplacesRetail()`; `MainMenuClassic` fallback when rail incomplete; Options stay **Reforged** (`OptionsMenuClassic`); fork-only menus (`GameModeBox`, `Trainer`, `OptionsMenuClassic`) still held; `WindowTransitionsReforged.ini` skipped under `-mod`.
- HUD: under full `-mod`, **keep** fork HUD path hold and **Control Bar Pro** (`ControlBarSchemeReforged` / `ControlBarProReforged` loads; `findSchemeForFaction` Pro path). When `growSideways` widens the command grid for 18-button mods, shift the **utility column** windows left by the same `step` so options / idle / chat / generals / beacon stay uncovered. Non-mod Pro path unchanged (same utility shift when wide grid grows).
- Pause/Quit: under full `-mod`, skip `dressQuitMenu` fork `UIStyle` shell painting and skip `MessageBoxDress` / `boxShell` on EXIT confirm (`QuitMessageBox`); keep button ID wiring and show-hide. Mod `QuitMenu` / `QuitMessageBox` art wins.
- Lobby readability: rules grid includes Starting Cash (left/top), half-width combo fields under `-mod`, and keeps Supply Pile Limit at right/bottom; Classic room chrome and dividers match mod-sampled strokes via `UIStyle::setFrameChrome`; rules combos use seat-sized donor template art from `styleRoomModTheme`.
- Gameplay layer: turn Reforged overlays off when a mod is loaded.

## Predicate

`GlobalData::modReplacesRetail()` — true when `m_mods` non-empty and `m_modFactions` false.

## Stages

| Stage | Checkpoint | Task |
| --- | --- | --- |
| Cleanup | Scratch artifacts gone | `plans/breakdown/task-cleanup-scratch.md` |
| 1 | ROTR data/maps/armies in Reforged shell | `plans/breakdown/task-stage1-engine.md` |
| 1 tests | Unit tests green | same + Auto runner |
| 2 | Mod menus + shell map | `plans/breakdown/task-stage2-menus.md` — **remediaed:** mod menus again; fork-only + Options Reforged; lobby room look v2 donor-theme + shared rules grid; **stroke skip** under `-mod` |
| 3 | Pro HUD under `-mod` + overlap + quit dress | `plans/breakdown/task-stage3-hud.md` — **remediaed:** Pro stays under `-mod`; utility shift on wide grid; `dressQuitMenu` + EXIT `MessageBoxDress` skip under `-mod` |
| Docs | README/CHANGELOG | `plans/breakdown/task-docs.md` |

## MUST NOT

- Touch any file under the GLM mod library.
- Load Hanpatch / Controlbar Pro in the Stage 1 verify stack.
- Commit, push, or open a PR (Order 67 only).
- Keep forcing `m_modFactions` for every full `-mod`.
- Load listed `*Reforged.ini` gameplay overlays when `modReplacesRetail()`.
- Change ModManager unless required (plan says no change).
- Switch to mod-owned `ControlBar.wnd` / retail ZH HUD under `-mod` (explicitly rejected).

## Remediae note (2026-11-27)

- Stage 2 lobby refresh kept `window\menus\skirmishgameoptionsmenu.wnd` fork-only for 16 Classic rows, re-enabled skirmish Classic/binder under `-mod`, and applied mod look through scoped donor-copy styling (`styleRoomModTheme`) without fixed RGB palettes.
- Rules grid layout is shared via `LayoutLobbyRulesTwoColumn` (skirmish `PageLobbySettings` and attached `LobbyRulesPanel`) and now includes Starting Cash at left row 0, widened labels, and `SupplyPileLimit` at right row 3.
- Classic `drawRoom` **decorative** divider/track strokes under `-mod` are **skipped** (donor border sampling alone left FRAME-blue on image-heavy ROTR layouts; product fix is skip paint, not hardcoded RGB).
- Stage 3 remediaed: under full `-mod`, **fork Pro HUD remains** (`hudHeld`, Pro scheme load/pick); wide-command-grid overlap fixed by shifting utility-column windows when `growSideways` expands the command plate; `dressQuitMenu` and EXIT `MessageBoxDress` skip fork `UIStyle` shell under `-mod`. Without `-mod`, fork Pro HUD unchanged.