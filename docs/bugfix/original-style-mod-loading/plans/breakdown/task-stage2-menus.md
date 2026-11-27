# Task: stage2-menus

**Role:** Builder (C++ GameClient)  
**Status:** remediaed — mod menus again under `modReplacesRetail()`; `MainMenuClassic` fallback kept; Options stay Reforged (`OptionsMenuClassic`); fork-only menus (`GameModeBox` / `Trainer` / `OptionsMenuClassic`) still held; `WindowTransitionsReforged.ini` skipped under `-mod`; shell map still Stage 1; **lobby room look remediae v2** (Classic on under `-mod` with donor theme copy, no hardcoded palette); **seat-row style remediae**; **Reforge rules panel remediae**
**Depends:** stage1-engine done (unit tests green)  
**Blocks:** stage3-hud  
**Complexity:** L

## Objective

Checkpoint 2 (original): with `modReplacesRetail()`, the mod's menus and shell map replace Reforged's menu chrome.  
**Remediae (locked):** mod MainMenu chrome again under `-mod` (revert fork-rail-only menu hold); `MainMenuClassic` when rail incomplete; Options Reforged; fork-only window files still held; HUD remains Stage 3 product split.  
**Remediae (Classic Skirmish / shutdown + lobby):** under `-mod`, stuck Skirmish was **not** a transition-group issue. `MainMenuShutdown` set `MainMenu.cpp`'s `isShuttingDown` while Classic `Update` checked a separate Classic `isShuttingDown` (never set on push), so `Shell` pending push never ran until ~Shell crash. Fix: `MainMenuClassicShutdown` + dispatch from `MainMenuShutdown` when `!menuComplete`; Skirmish uses EA `reverse("MainMenuSinglePlayerMenuBackSkirmish")` before push (not five `remove()`s). `Shell::destroyScreenStack` clears `m_pendingPush` / `m_pendingPushName` before teardown.  
**Remediae (lobby room look):** under `-mod`, fork Reforged lobby chrome (`initRoomLook` draw/title-hide/fork reposition) fights mod `SkirmishGameOptionsMenu.wnd` geometry. Fix: `SetLobbyRoomClassic(FALSE)` + `SetLobbyRowBinder(NULL)` when `modReplacesRetail()`; `initRoomLook` returns before `drawRoom` / title-hide / fork chrome when mod.  
**Remediae (Classic main-menu save chrome):** restore EA selective visibility — `showSelectiveButtons`; `SHOW_NONE` at Classic init; `SHOW_side` on USA/GLA/China difficulty entry; `SHOW_NONE` on leave/back — **not** permanent strip of all six save/load buttons.
**Remediae (rules panel + seat style):** under `modReplacesRetail()`, `initRoomLook` resolves the seat row windows but leaves the mod's seat-row style intact: it does not call `styleRoomCombo`, set `drawRoomNameEntry` / row fonts, or set seat-combo drop-down pitch, then styles only the rules page with `styleRoomRulesPage` and returns before `drawRoom`, title hiding, key styling, tabs, and fork repositioning. In the mod's skirmish lobby, `AttachLobbyRulesPanel` loads fork-only `Menus/LobbyRulesPanel.wnd` into a host layout without `PageLobbySettings`, placing Reforge rules over the hidden battle honours and win/loss record windows, also hiding dead game-speed, battle-honours, and superweapon-limit controls; the mod's Starting Cash remains in use and only the panel gets Reforge styling.
**Remediae (lobby room look v2 / locked):** hold `window\menus\skirmishgameoptionsmenu.wnd` as fork-only so authored Classic rows stay at 16 under `-mod`; re-enable Classic room flow in skirmish (`SetLobbyRoomClassic(!skirmishDirectStrike)` and binder only gated by Direct Strike). Under `modReplacesRetail()`, still run Classic placement/scroll/title-hide/draw path but skip `styleRoomCombo`, `styleRoomRulesPage`, and `UIStyle::setMenuKey`; instead `styleRoomModTheme` does a donor load of the active mod's `SkirmishGameOptionsMenu.wnd` (scoped bypass of fork-only hold for donor load only), copies enabled/disabled/hilite draw data and colors to live seat combos/rules/start-back, then destroys donor. No hardcoded per-mod palette.
**Remediae (rules two-column extraction / locked):** extracted `LayoutLobbyRulesTwoColumn` and now call it from `AttachLobbyRulesPanel` and skirmish init under `-mod` when `PageLobbySettings` exists. Grid: Starting Cash/Superweapons/Income/TechRespawn in col0 rows0-3; GameSpeed/UnitLimit/DayNight/SupplyPileLimit in col1 rows0-3; label width widened to avoid clipping. **Remediae (lobby strokes / locked):** under `-mod`, `UIStyle::setFrameChrome` tints `frameA` / header rule / tick marks from mod-sampled `ButtonStart` (and fallbacks); inner room dividers use `theRoomStroke` / `theRoomEdge`. Rules combos copy seat-sized donor template art, not oversized rules `ComboBox*` images.

## Locked plan

`c:\Users\ZeroTwo\.cursor\plans\fix_rotr_army_list_55361592.plan.md`  
HUD overlap / quit dress / lobby strokes (Stage 3): `c:\Users\ZeroTwo\.cursor\plans\fix_pro_hud_overlap_9c99ea03.plan.md` — **Pro stays under `-mod`**; not mod-owned ControlBar  
Lobby room look remediae: `remediae_lobby_room_look_68862250.plan.md`

## MUST MATCH

- Split `FileSystem::isForkUIPath` into menu paths (`Window\Menus\*`, `Language.ini`, `HeaderTemplate.ini`, `ShellMenuScheme.ini`, `WindowTransitions.ini`, the shell image sheets) and HUD paths (the rest). While `modReplacesRetail()`, a **menu** path is answered by retail's copy or the mod's; fork loose menu copies and menu-related `Reforged*.big` entries are skipped so **mod menu chrome** wins. **HUD path hold** stays under full `-mod` so **fork Control Bar Pro** wins (same as non-mod); wide-grid utility shift is Stage 3 overlap fix (`task-stage3-hud.md`). **Do not** release HUD hold for mod `ControlBar.wnd` under `-mod`.
- Do **not** load `WindowTransitionsReforged.ini` when `modReplacesRetail()`.
- Fork-only menu layouts still findable: `GameModeBox.wnd`, `Trainer.wnd`, `OptionsMenuClassic.wnd` (held on fork even under `-mod`).
- When `findMenuWindows()` reports no rail, EA's main menu logic runs instead of the dead `break`: EA init/update/input/system in `MainMenuClassic.cpp`; `MainMenu.cpp` dispatches when `menuComplete` is false (**fallback kept**).
- For each of the fork's 45 masters under `GeneralsMD/Code/Data/Window` that retail or the mod also has, list fork-added window names, null-safe callbacks when absent (mod archive read-only).
- Options exception: `Shell::optionsLayoutFile` stays Reforged's (`OptionsMenuClassic`).
- Classic Skirmish under `-mod`: **shutdown alignment** — `MainMenuClassicShutdown` wired from `MainMenuShutdown` when `!menuComplete` so Classic `isShuttingDown` matches push lifecycle (fixes stuck Skirmish / deferred `Shell::push`). Skirmish path uses EA `reverse("MainMenuSinglePlayerMenuBackSkirmish")` before push, not clearing five MainMenu transition groups. `Shell::destroyScreenStack` clears `m_pendingPush` / `m_pendingPushName` before teardown.
- **Lobby room Classic off under `-mod`:** when `modReplacesRetail()`, Skirmish (and analogous lobby inits) call `SetLobbyRoomClassic(FALSE)` and `SetLobbyRowBinder(NULL)`; `GUIUtil::initRoomLook` resolves the row windows but under `-mod` does not call `styleRoomCombo`, set `drawRoomNameEntry` / row fonts, or set seat-combo drop-down pitch, then styles only the rules page with `styleRoomRulesPage` and returns before `drawRoom`, title hide, key styling, tabs, and fork tab reposition — the mod layout keeps its own seat-row style.
- **Reforge rules panel in the mod's skirmish lobby:** when `modReplacesRetail()` and the winning `SkirmishGameOptionsMenu.wnd` has no `PageLobbySettings` but has `ListboxInfo` and `ComboBoxStartingCash`, `AttachLobbyRulesPanel` (GUIUtil) loads fork-only `Menus/LobbyRulesPanel.wnd` and hangs it in the host layout over the battle honours list and win/loss record texts, hiding both sets of replaced windows. It also hides dead `SliderGameSpeed`, `StaticTextGameSpeed`, `StaticTextBattleHonors1`, and `CheckboxLimitSuperweapons`. The panel carries Superweapons, Income Sharing, Tech Respawn, Supply Pile Limit, Game Speed, Unit Limit, and Day/Night controls in two columns and four rows; the mod layout's `ComboBoxStartingCash` stays in use, only the panel wears Reforge style, and `LobbyRulesPanel.wnd` is fork-only so `-mod` can find it. It is called from `InitSkirmishGameGadgets` after resolving the parent window and before gadget lookups; LAN and online lobbies are unchanged, and without `-mod` nothing changes.
- **Main menu save chrome (selective, not permanent hide):** `MainMenuClassicInit` ports EA `initialHide()` then `showSelectiveButtons(SHOW_NONE)`; USA/GLA/China difficulty entry calls `showSelectiveButtons(SHOW_USA|SHOW_GLA|SHOW_CHINA)` for that side's Recent Save + Load only; leave/back calls `showSelectiveButtons(SHOW_NONE)` — default Classic main menu has **no floating save cluster**; campaign side menus show **that side's** pair only.

## MUST NOT

- Touch GLM mod library files (read-only OK for Window list).
- Implement Stage 3 Control Bar behavior (see `task-stage3-hud.md`).
- Change Stage 1 data precedence / overlays.
- Commit/push.
- Invent Hanpatch-specific code.
- Re-hold fork Reforged rail as sole menu chrome under `-mod` (product split: mod MainMenu).
- Permanently hide all six save/load buttons in `MainMenuClassicInit` (prior wrong remediae).

## Owned files

- `GeneralsMD/Code/GameEngine/Include/Common/FileSystem.h`
- `GeneralsMD/Code/GameEngine/Source/Common/System/FileSystem.cpp`
- `GeneralsMD/Code/GameEngine/Source/Common/System/ArchiveFileSystem.cpp` (menu path hold gated by `modReplacesRetail()`; **HUD hold stays** under `-mod` for Pro — see `task-stage3-hud.md`)
- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/GUICallbacks/Menus/MainMenu.cpp`
- `MainMenuClassic.cpp` (+ header / CMakeLists entry as needed)
- Other menu callback `.cpp` files under `GUICallbacks/Menus/` as required by the screen audit
- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/Shell/Shell.cpp` (options stay Reforged — verify only / no change unless required)
- `GeneralsMD/Code/GameEngine/Include/GameNetwork/GUIUtil.h`
- `GeneralsMD/Code/GameEngine/Source/GameNetwork/GUIUtil.cpp` (`initRoomLook` early return under mod; lobby Classic flag)
- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/GUICallbacks/Menus/SkirmishGameOptionsMenu.cpp` (`SetLobbyRoomClassic` / binder when mod)
- `GeneralsMD/Code/Data/Window/Menus/LobbyRulesPanel.wnd`
- `GeneralsMD/Code/CMakeLists.txt` if new source added
- Tests only if a unit-level gate is natural; do not invent UI unit tests for visual layout

## Ordered steps

1. Introduce `FileSystem::isForkMenuPath` (menu subset of `isForkUIPath`) and keep `isForkUIPath` for HUD. Gate menu "ours" holding with `modReplacesRetail()` so **retail/mod menus win**. **HUD hold remains** under full `-mod` for fork Pro (`task-stage3-hud.md` documents overlap utility shift only).
2. Skip `WindowTransitionsReforged.ini` when `modReplacesRetail()`.
3. Ensure fork-only layouts (`GameModeBox.wnd`, `Trainer.wnd`, `OptionsMenuClassic.wnd`) remain findable under `-mod`.
4. Keep `MainMenuClassic.cpp` dispatch when `!menuComplete` (no removal).
5. Classic Skirmish under `-mod`: implement `MainMenuClassicShutdown` + `MainMenuShutdown` dispatch when `!menuComplete`; Skirmish `reverse("MainMenuSinglePlayerMenuBackSkirmish")` before push; `Shell::destroyScreenStack` pending-push clear.
6. **Lobby room look:** `SkirmishGameOptionsMenu` (and peer lobby inits as needed): `SetLobbyRoomClassic(FALSE)` + `SetLobbyRowBinder(NULL)` when `modReplacesRetail()`; `initRoomLook` early return before fork draw/title-hide/reposition when mod.
7. **Selective save chrome:** `MainMenuClassicInit` — EA `initialHide()` + `showSelectiveButtons(SHOW_NONE)`; wire USA/GLA/China difficulty to `SHOW_side`; back/leave to `SHOW_NONE` (not permanent `winHide` on all six).
8. **Seat-row style under `-mod`:** `initRoomLook` resolves row windows, leaves the mod's style intact without `styleRoomCombo`, `drawRoomNameEntry` / row fonts, or seat-combo drop-down pitch, applies only `styleRoomRulesPage`, then returns before `drawRoom`, title hide, key styling, tabs, and fork reposition.
9. **Reforge rules panel:** in `InitSkirmishGameGadgets`, after resolving the parent and before gadget lookups, call `AttachLobbyRulesPanel` for the `-mod` skirmish layout shape; load fork-only `LobbyRulesPanel.wnd`, place it over and hide the medals and win/loss windows, hide the dead controls, retain mod Starting Cash, and leave LAN/online and non-mod behavior unchanged.
10. Audit fork Window masters vs retail/mod: null-safe every fork-only window lookup in callbacks.
11. Do not run builds/tests — name Auto commands.
12. Handoff with LOCK/PROOF pairs.

## Proof / Auto commands (name only)

```
.\build.bat Release generals
.\build.bat Release test_gameengine
build64\Release\test_gameengine.exe modfactions_ --exclude=mod_switches
```

Manual later (ROTR 1.87 `-mod`, quoted path): **mod** MainMenu / shell map; Options still Reforged; Solo → Skirmish lobby shows **mod** geometry (honors beside rules; no fork column heads over seats / medals under Starting Cash); seat rows in the mod's style; rules panel where the medals and win/loss record were; Starting Cash still the mod's; panel settings take effect in a match; Classic main menu default **no** floating save cluster; USA/GLA/China show that side's Recent Save + Load; leave → hidden again.

## Decision boundary

If EA MainMenu recovery from `49843ea4b` is incomplete relative to today's rail code: STOP blocked with Questions — do not invent a third menu design.

## Handoff

status complete|blocked|handoff  
LOCK/PROOF per MUST MATCH (include Classic Skirmish shutdown/push + lobby room look + selective save rows when applicable)  
Exact Auto commands  
Proposed commit message (do not commit)

### LOCK/PROOF (docs remediae)

| LOCK | PROOF |
| --- | --- |
| Mod menus again under `modReplacesRetail()` | README Objective + Stage 2 table; MUST MATCH menu path precedence |
| `MainMenuClassic` fallback kept | MUST MATCH bullet 4; step 4 |
| Options Reforged (`OptionsMenuClassic`) | MUST MATCH bullet 5; MUST NOT unchanged |
| Fork-only menus still held | MUST MATCH bullet 3; step 3 |
| `WindowTransitionsReforged` skipped under `-mod` | MUST MATCH bullet 2; step 2 |
| Classic Skirmish: `MainMenuClassicShutdown` + `reverse(...Skirmish)` before push; Shell pending-push clear | MUST MATCH Skirmish shutdown bullets; step 5 — lobby opens under `-mod`, not stuck on main menu |
| Seat rows retain the mod's style under `modReplacesRetail()` | MUST MATCH lobby room look bullet; step 8 — no mod seat-row restyle, row fonts, or combo pitch before the early return |
| Reforge rules panel attaches in the mod's skirmish lobby | MUST MATCH rules panel bullet; step 9 — panel replaces medals/record controls, retains mod Starting Cash, and applies settings in a match |
| Main menu: selective `showSelectiveButtons` (not permanent six-button hide) | MUST MATCH save-chrome bullet; step 7 — no floating cluster at Classic default; side pair on USA/GLA/China; hidden on leave |

**Docs remediae status:** complete (lobby room look + selective save re-lock)

**Docs remediae status (2026-11-27 refresh):** complete (fork-only `SkirmishGameOptionsMenu.wnd`, scoped donor bypass + `styleRoomModTheme`, `LayoutLobbyRulesTwoColumn` with Starting Cash at col0 row0 and `SupplyPileLimit` at col1 row3, mod **frame chrome** + rules **seat-sized** combo theme, skirmish Classic re-enabled under `-mod`).

**Docs remediae status (Pro overlap plan):** complete (stage2 HUD hold bullet + stroke skip; stage3/README Pro-under-mod; mod-own HUD split struck).

**LOCK/PROOF quote:** *Under `-mod`: stuck Skirmish fixed by `MainMenuClassicShutdown` + dispatch when `!menuComplete`, EA `reverse("MainMenuSinglePlayerMenuBackSkirmish")` before push, and `Shell::destroyScreenStack` pending-push clear. Wrong lobby geometry fixed by `SetLobbyRoomClassic(FALSE)` + null binder when mod and `initRoomLook` return before fork `drawRoom`/title-hide/reposition. Wrong save chrome fixed by restoring EA `showSelectiveButtons` (`SHOW_NONE` at init, `SHOW_side` on faction difficulty, `SHOW_NONE` on leave) — not permanent hide of all six buttons.*