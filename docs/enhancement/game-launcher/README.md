# Game Launcher UI

Status: **in progress**

## Objective

Rebrand and redesign `Tools/ModManager` into a Game Launcher (pure Rust egui, Tauri host unchanged folder).

## Locked plan

Canonical lock: Cursor plan `game_launcher_ui_e169d997` (user vault plans) — also mirrored in conversation. Canvas wireframe: `canvases/game-launcher-ui.canvas.tsx`.

## User lock bullets (MUST)

- Home: hero from `Install_Final.bmp` (mod version or vanilla game dir).
- Home action row: **one** Window-mode **toggle** (left of Launch) cycling **Full Screen** → Windowed → Borderless; **Launch** center; **Quick start** checkbox right.
- Bottom bar: Game Settings | Mod Selector | Game Path.
- Game Settings = **same layout as in-game Options screenshots**: tab strip + multi-column groups (Screen/Picture/…, Quality/Image/…, etc.) with real checkboxes/combos/sliders; Defaults/Discard/Save. Settings and Mod Selector paint **full-page** (`paint_page_background` on `max_rect`, thin margin only — no inset overlay card). Not a tab+summary blurb. Not command preview / startup tags.
- Mod Selector = GenLauncher IA + Settings-matched chrome: tabs Mods / Patches for X / Addons for X only (**no Maps tab**, **no Vanilla row**); click selected mod again to deselect (retail); accent group cards with version combo + Delete on the **right** (no list preview banner); tab row top-right ADD MOD!/PATCH!/ADDON! (GenLauncher catalog download into `Mods/`) + Add from files (local folder/zip); no progress stub or online Update/Changelog.
- Game Path = native picker only for `generals.exe`; Mods library at `<exe parent>/Mods/`.
- Launch: `-rk7` + one of `-fullscreen`/`-win`/`-borderless` + optional `-quickstart`; Vanilla no `-mod`; mod gets `-mod` + `-modpatch` for enabled patch/addon/map; copy splash beside exe (vanilla bak).

## MUST NOT

- Three separate window-mode buttons (must be one cycling toggle).
- Label "Full" — must be **"Full Screen"**.
- Command preview / startup-tag checkboxes as Game Settings content.
- Quick start or Home window-mode CLI control on Game Settings page.
- Vanilla entry in the Mods list; Maps tab; listing patches/addons as top-level mod cards.
- Signature / hash verify on catalog downloads.
- Commit/push (Order 67 only).

## Acceptance-to-proof matrix

| Outcome | Success | Rejection | State preservation | Proof layer |
| --- | --- | --- | --- | --- |
| Scanner finds Maps under mod | `ModEntry.maps` populated from `Maps/Name/Version` | Missing Maps → empty vec | Patches/addons unchanged | Unit test in scanner |
| Config migrates windowed | `windowed: true` → `window_mode: windowed` | Bad JSON → defaults | Selections preserved when possible | Unit or load round-trip |
| Import places addon under selected mod | Files under `Mods/<Mod>/Addons/...` | No mod selected → error status | Other mods untouched | Unit test with tempdir |
| Splash resolve | Mod BMP preferred else game BMP | Missing → no panic | Game BMP bak created once on first overwrite | Unit test resolve/backup helpers |
| cargo check | Exits 0 | Compile errors | n/a | `cargo check` in Tools/ModManager |
| Scanner existing RoTR layout test | Still passes | Regress | n/a | `cargo test` scanner |

## Tasks

See `plans/breakdown/`.
