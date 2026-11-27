# Task: UI shell (Game Launcher egui)

Status: **pending** (blocked on foundation + import-splash)  
Role: UI Builder  
Depends: task-foundation, task-import-splash  
Parallel: no

## Objective

Replace ModManager egui layout with Game Launcher pages matching locked plan + canvas IA.

## Canvas / screenshot lock sources

- Wireframe: `canvases/game-launcher-ui.canvas.tsx`
- Mod Selector IA: GenLauncher screenshot `assets/image-316d5f12-f305-41bd-a0ae-6459f590289b.png` — mirror tabs → ADD row → scrollable cards; no online Update/Changelog.

## MUST MATCH

- Pages: Home | Game Settings | Mod Selector; Game Path = native `rfd` file picker for generals.exe (no page).
- Home: hero splash texture; target label; action row **left→right**: **one** Window-mode toggle (label **Full Screen** / Windowed / Borderless, click cycles) | **Launch** | **Quick start** checkbox.
- Bottom bar: Game Settings | Mod Selector | Game Path.
- Game Settings: **layout fidelity to Options screenshots** — same tabs and column groups with visible controls (not summary text); GROUP_LAYOUT from `optionsmenu_layout.py`; Defaults/Discard/Save footer; full-page background (no inset overlay card on Settings/Mods); **No** command preview / startup-tag page.
- Mod Selector: GenLauncher card chrome from screenshot — title + Latest Version on **left**; **bordered version dropdown + Delete button flush on the top-right of the same row** (not under title, not a pill); banner; progress strip; tabs Mods/Patches/Addons only; click selected to deselect; Back.
- Launch: `-rk7` + window flag + optional `-quickstart`; Vanilla no `-mod`; else `-mod` + `-modpatch` for enabled patches/addons/maps; call splash install/restore; save selection.
- Titles: Game Launcher in main.rs + tauri.conf.json productName/window title.

## MUST NOT

- Three window-mode buttons.
- Label "Full" (must be "Full Screen").
- Window mode or Quick start on Game Settings.
- Patches/addons/maps as top-level list rows.
- Invent new pages or JS frontend.
- Commit/push.

## Owned files

- `Tools/ModManager/src/app.rs`
- `Tools/ModManager/src/main.rs`
- `Tools/ModManager/tauri.conf.json`
- Touch other src only for wiring imports

## Ordered steps

1. `Page` enum + navigation.
2. Home hero + action row + bottom bar.
3. Game Settings page.
4. Mod Selector list/detail/import buttons calling import module + rfd.
5. Game Path rfd → update config → ensure Mods dir → rescan.
6. Launch command + splash + spawn.
7. Rebrand titles.

## Proof

- Source inspection of action row (single cycle button + checkbox).
- `cargo check` via Auto Test Runner after handoff.

## Handoff

Cite lock↔file locations for Home action row and Mod Selector structure.
