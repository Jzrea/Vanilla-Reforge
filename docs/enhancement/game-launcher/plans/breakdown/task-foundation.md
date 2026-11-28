# Task: foundation (config + scanner + deps)

Status: **in progress**  
Role: Backend Builder  
Depends: none  
Parallel: no

## Objective

Wire Game Launcher config, Mods path derivation, scanner Maps support, and Cargo deps used by later import/splash/UI tasks.

## MUST MATCH (locked plan)

- Config: replace `windowed: bool` with `window_mode: "fullscreen" | "windowed" | "borderless"` (default `fullscreen`) and `quick_start: bool` (default `false`). Migrate old `windowed: true` → `windowed` mode on load.
- Persist `window_mode` and `quick_start` in config.
- Create/use `<generals.exe parent>/Mods/` as managed library (helper to derive path; create if missing).
- Scanner: Version folders skip reserved names `Patches`, `Addons`, `Maps`; extend `ModEntry` with `maps: Vec<VariantEntry>`.
- `ModSelection` extend with `maps: Vec<String>`.
- Cargo.toml: add `rfd`, `image` (BMP), `zip` (do not remove egui/eframe/tauri).

## MUST NOT

- Implement full egui page UI in this task (leave app.rs functional or minimally compiling against new config API).
- Commit/push.
- Invent alternate config keys beyond the lock.

## Owned files

- `Tools/GameLauncher/Cargo.toml`
- `Tools/GameLauncher/src/config.rs`
- `Tools/GameLauncher/src/scanner.rs`
- `Tools/GameLauncher/src/main.rs` / `app.rs` only as needed to compile against new config fields

## Ordered steps

1. Add deps to Cargo.toml.
2. Implement `WindowMode` enum + serde; `quick_start`; migrate `windowed`.
3. Add `mods_library_path(exe) -> PathBuf` creating `Mods` if missing; keep optional glm override defaulting to that path.
4. Scanner: skip `Maps`; fill `maps`; update unit test for Maps folder + keep existing RoTR test.
5. Extend `ModSelection.maps`.
6. Ensure crate compiles (`cargo check` is for Auto Test Runner — do not run tests yourself; you may `cargo check` only if needed for compile — prefer leave check to Test Runner). Prefer compile via editing until sound; **TEST AND SCRIPT BAN** applies — do not run cargo test.

## Test plan (for Auto runner later)

- `cargo test -p game-launcher` (or `cargo test` in Tools/GameLauncher) — scanner Maps + legacy layout.
- Config migrate: add a small unit test if feasible without scripts from builder.

## Handoff

Report paths changed, API surface for UI (`WindowMode`, mods path helper, `ModEntry.maps`), Solutions already tried if blocked.
