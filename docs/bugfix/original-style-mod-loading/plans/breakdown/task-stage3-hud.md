# Task: stage3-hud

**Role:** Builder (C++ ControlBar + lobby visuals)  
**Status:** remediaed — **fork Control Bar Pro stays under full `-mod`**; wide-grid utility overlap fixed via column shift; pause `dressQuitMenu` and EXIT `MessageBoxDress` fork dress skipped under `-mod`; lobby decorative strokes skipped under `-mod`  
**Depends:** stage2 menus landed and compile green  
**Complexity:** L

## Objective

Checkpoint 3 remediae (overlap + lobby/exit): under `modReplacesRetail()`, keep **fork Control Bar Pro** (same product as non-mod). Fix **only** the bar bug where `growSideways` widens the command plate and covers the utility column. Under `-mod`, skip fork quit/EXIT `UIStyle` dress so mod pause/confirm art shows; skip Classic lobby **decorative** room strokes. Without `-mod`, fork Pro HUD stays unchanged.

**Not in scope:** mod-owned `ControlBar.wnd` / releasing HUD path hold under `-mod` (mistaken prior remediae — reverted).

## Locked plan

`c:\Users\ZeroTwo\.cursor\plans\fix_pro_hud_overlap_9c99ea03.plan.md`

## MUST MATCH

- Under `modReplacesRetail()`, **keep** fork HUD path hold in loose/archive precedence (`hudHeld` / `isForkUIPath` hold **not** gated off by `!modReplaces`).
- Under `modReplacesRetail()`, **always** load `ControlBarSchemeReforged.ini` / `ControlBarProReforged.ini`; `findSchemeForFaction()` uses **Pro** scheme selection (`proOnly = TRUE`), not mod bar schemes.
- When `m_commandGridWide` / `growSideways` widens `CommandWindow` by `step`, shift **utility column** windows left by `step` (`ButtonOptions`, `PopupCommunicator`, idle-worker buttons, `ButtonSelectArmy`, `ButtonGeneral`, `ButtonPlaceBeacon`, and matching Pro block-input siblings on that column) so options/idle/chat/generals/beacon stay clickable and uncovered.
- Under `modReplacesRetail()`, `dressQuitMenu` skips fork `UIStyle` box/rail painting while keeping existing button ID wiring; mod `QuitMenu.wnd` / `QuitNoSave.wnd` resolve normally.
- Under `modReplacesRetail()`, `MessageBoxDress` early-outs (no `boxShell` / Reforge place) so mod `QuitMessageBox.wnd` art shows on EXIT confirm; keep Yes/No wiring and show-hide.
- `LayoutLobbyRulesTwoColumn` includes `StartingCashLabel` / `ComboBoxStartingCash`, widened labels, and keeps `SupplyPileLimit` at right column bottom; tighten label fraction / rules-page font under `-mod` when still unreadable.
- Classic `drawRoom` under `-mod` tints `frameA` through `UIStyle::setFrameChrome` and draws inner dividers with `theRoomStroke` / `theRoomEdge`; keep Classic seat/rules placement and seat-sized rules combo copy in `styleRoomModTheme`.

## MUST NOT

- Edit the locked plan file.
- Hardcode ROTR RGB values.
- Release HUD hold or force mod/retail ControlBar schemes under `-mod`.
- Add `QuitMenu`/`QuitNoSave` to fork-only path lists.
- Commit/push/open PR.

## Owned files

- `GeneralsMD/Code/GameEngine/Source/Common/System/FileSystem.cpp`
- `GeneralsMD/Code/GameEngine/Source/Common/System/ArchiveFileSystem.cpp`
- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/ControlBar/ControlBar.cpp` (utility column shift on wide grid)
- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/ControlBar/ControlBarScheme.cpp`
- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/GUICallbacks/Menus/QuitMenu.cpp`
- `GeneralsMD/Code/GameEngine/Source/GameClient/GUI/GUICallbacks/MessageBox.cpp` (`MessageBoxDress` early-out under `-mod`)
- `GeneralsMD/Code/GameEngine/Source/GameNetwork/GUIUtil.cpp` (`drawRoom` stroke skip; rules layout)

## Auto commands (name only)

```
.\build.bat Release test_gameengine
.\build.bat Release generals
```

## Handoff

**Docs overlap remediae (this task file + README + stage2 stroke note):** complete — Pro under `-mod`; utility shift; lobby stroke skip; EXIT MessageBox dress skip; mod-own HUD product split struck.