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

### Mod Selector (GenLauncher layout)

Tabs: **Mods** | **Patches for &lt;mod&gt;** | **Addons for &lt;mod&gt;** (patches and addons tabs require a selected mod).

- **Mods** — card list with mod name, **Latest Version**, banner area, and a right-aligned chrome row: version combo, **Delete**, and dropdown marker. **ADD MOD!** imports from a folder; **Add from files** imports a folder or zip archive.
- Click a mod card or title to select it; **click the selected mod again to deselect** (retail, no `-mod`).
- **Patches** / **Addons** — checkboxes per variant (`name / version`) and **Delete** per row; **ADD PATCH!** / **ADD ADDON!** plus **Add from files** for folder or archive import.

There is no Vanilla row in the mod list and no separate Maps tab; maps under a mod are loaded via the mod stack, not as top-level cards.

### Game Settings

Mirrors the in-game **Options** menu: tab strip (**Display**, **Graphics**, **Effects**, **Water**, **Audio**, **Controls**, **Interface**, **Network**, **Hotkeys**) with grouped controls. Edits read and write **`Options.ini`** in your `Command and Conquer Generals Zero Hour Data` folder. Footer **Defaults**, **Discard**, and **Save** (equal size) match Options behavior — **Save** writes to disk, **Discard** reverts the draft, **Defaults** restores built-in defaults.

Window mode and Quick start live on **Home**, not here.

### Mod library path and import

Mods live under **`<generals.exe parent>/Mods/`** in GenLauncher-style layout:

```text
Mods/<ModName>/<Version>/          # .gib / .big and loose data
Mods/<ModName>/Patches/<Name>/<Version>/
Mods/<ModName>/Addons/<Name>/<Version>/
```

Import copies a chosen folder or zip into the right place under `Mods/`. The scanner rescans the tree after import or delete.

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
- The launcher does not download mods, serve a catalog, or verify signatures.