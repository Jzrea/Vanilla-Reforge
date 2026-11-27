# ModManager (Game Launcher)

`Tools/ModManager` is a Tauri 2 host with a Rust-only native `egui` UI: the **Game Launcher** for Zero Hour Reforged. It launches retail or a mod stack, edits the same **Options.ini** settings as the in-game Options menu, and manages mods beside your `generals.exe`.

## Run (Cargo-only)

From `Tools/ModManager`:

```powershell
cargo tauri dev
```

Build:

```powershell
cargo tauri build
```

Fast compile check:

```powershell
cargo check
```

## UI overview

Top navigation: **Home** | **Game Settings** | **Mod Selector** (plus a **Target** label for the current mod version or Retail).

### Home

- **Hero splash** from `Install_Final.bmp` in the selected mod version folder, or from the game directory when nothing is selected.
- Action row (left to right):
  - **Full Screen** toggle — one button cycling **Full Screen** → Windowed → Borderless (saved in config).
  - **Launch** — starts `generals.exe` with `-rk7`, the chosen window mode, optional `-quickstart`, and `-mod` / `-modpatch` when a mod is selected.
  - **Quick start** checkbox — passes `-quickstart` on launch.

### Bottom bar (all pages)

**Game Settings** | **Mod Selector** | **Game Path** (native file picker for `generals.exe` only).

Setting the game path also points the mod library at `<generals.exe parent>/Mods/` and creates that folder if needed.

### Mod Selector (Settings-matched shell + GenLauncher IA)

Tabs: **Mods** | **Patches for &lt;mod&gt;** | **Addons for &lt;mod&gt;** (patches and addons tabs require a selected mod). Layout matches **Game Settings**: full-page wash, constrained scroll body.

- Tab row top-right: **ADD MOD!** (Mods tab only) and **Add from files** (all tabs). **Add from files** disables on Patches/Addons until a mod is selected.
- **ADD MOD!** opens the GenLauncher ZH catalog (GitHub YAML), lets you pick a mod, then starts a background download into `Mods/` and closes the dialog. Progress shows on the Mods-page card **banner** (grayscale art with color reveal by fraction). On **Patches** / **Addons**, in-tab **Install** on catalog-only rows starts the same background worker; progress fills that **row** left→right (no banner). Only one catalog install at a time; **Cancel** on the downloading card/row.
- **Add from files** stays local: folder or `.zip` import into the GenLauncher-shaped tree.
- **Mods** — Settings-style accent group cards with mod name, **Latest Version**, GenLauncher banner (`UIImageSourceLink`; `Install_Final.bmp` only if no banner), and right-aligned version combo + **Delete**.
- Click the mod title/latest-version block or banner to select it; **click again to deselect** (retail, no `-mod`). Selected cards use splash-theme accent wash (not a gray title pill).
- Catalog YAML `ColorsInformation` (when present) drives launcher accent/glow on select; otherwise accents sample from splash/`UIImage`. Catalog installs write `GenLauncherData.yaml` into the version folder for offline reuse.
- **Patches** / **Addons** — list GenLauncher catalog entries for the selected mod: catalog-only rows offer **Install** on the tab; installed variants show as accent group rows with checkboxes (`name / version`) and **Delete**.

There is no Vanilla row in the mod list and no separate Maps tab; maps under a mod are loaded via the mod stack, not as top-level cards.

### Game Settings

Mirrors the in-game **Options** menu: tab strip (**Display**, **Graphics**, **Effects**, **Water**, **Audio**, **Controls**, **Interface**, **Network**, **Hotkeys**) with grouped controls. Edits read and write **`Options.ini`** (and **`Hotkeys.ini`** on the Hotkeys tab) via the same path as the engine (`findUserDataDirectory`: `Documents\Command and Conquer Generals Zero Hour Data`, or `%LOCALAPPDATA%\…` when Documents is not writable). Load/save use the game’s `key = value` format and the same ini keys/inversions as Options Accept (e.g. `UseShadowVolumes`, inverted `DynamicLOD` / Texture Resolution). Home window mode follows `WindowMode`. Footer **Defaults**, **Discard**, and **Save** match Options — **Save** writes to disk, **Discard** reverts, **Defaults** restores built-in defaults.

**Hotkeys** mirrors the in-game Options Hotkeys commands UX: categorized command list, chord display, clash highlighting, note line, and **CHANGE** / **NO KEY** / **GAME'S KEY** with key capture. Command Bar is a simplified override list (no faction/object/cameo browser in this pass). The catalog loads `CommandMap.ini` from the game path (loose file or language `*.big`).

Window mode and Quick start live on **Home**, not here.

### Mod library path and import

Mods live under **`<generals.exe parent>/Mods/`** in GenLauncher-style layout:

```text
Mods/<ModName>/<Version>/          # .gib / .big and loose data
Mods/<ModName>/Patches/<Name>/<Version>/
Mods/<ModName>/Addons/<Name>/<Version>/
```

**ADD MOD!** and in-tab **Install** on Patches/Addons fetch [GenLauncherModsData](https://github.com/p0ls3r/GenLauncherModsData) (`ReposModificationDataZH3.yaml`), then install asynchronously via S3 (when the manifest has host+folder) or HTTP archive (zip/rar/7z; rar/7z need 7-Zip on PATH). Progress is on the Mods banner (color reveal) or the Patches/Addons list row (accent fill). **Add from files** copies a chosen folder or zip into the right place under `Mods/`. The scanner rescans after import, catalog install, or delete.

### Splash on launch

Before starting the game, the launcher prepares `Install_Final.bmp` next to `generals.exe`:

- **Retail** — restores the backed-up vanilla splash (`Install_Final.bmp.vanilla.bak`) if one exists.
- **Mod** — backs up the game splash once, then copies the mod version’s `Install_Final.bmp` (or the game file if the mod has none).

The Home hero uses the same resolution order (mod version splash, else game splash).

## Notes

- No Svelte/React/Vue frontend package is used.
- The Tauri host window is inert/minimal (`ui/index.html`); all interactive UI is Rust `egui`.
- **Single instance** — a named Windows mutex (`Local\com.cncgeneralszhreforged.modmanager.SingleInstance`, matching the Tauri `identifier`) ensures only one launcher process runs; a second launch focuses the existing **Game Launcher** window and exits. (No `tauri-plugin-single-instance`: there is no Tauri Builder runtime.)
- Config is stored at `%APPDATA%\CnCGeneralsZH-Reforged\ModManager\config.json` (game path, window mode, quick start, last mod, per-mod version/patch/addon selections).
- Catalog install uses the public GenLauncher ZH list; signature verification is not performed.