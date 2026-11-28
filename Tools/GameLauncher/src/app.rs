use crate::catalog::{self, CatalogEntry, CatalogKind, ModificationManifest};
use crate::config::{mods_library_path, AppConfig, ModSelection, WindowMode};
use crate::download::{self, InstallRequest};
use crate::exe_arch;
use crate::command_bar::{
    self, bar_clashes, bar_letter_for_slot, button_keys_from_draft, file_button_name, fixed_button_key,
    CommandBarCatalog, HotkeyScheme,
};
use crate::command_catalog::{category_label, CommandCatalog, CATEGORY_ORDER};
use crate::hotkeys_ini::{
    can_clash, chord_text, hotkeys_ini_path_for, is_key_name, modifier_name, HotkeyBinding,
    HotkeysIni,
};
use crate::options_catalog::{
    BLOOM_ITEMS, CLOUD_STYLE_ITEMS, DETAIL_PRESET_ITEMS, FRAME_RATE_LIMIT_ITEMS,
    FULLSCREEN_SCALING_ITEMS, GAME_SPEED_ITEMS, HEALTH_BARS_ITEMS, HEALTH_BAR_COLORS_ITEMS,
    HUD_LAYOUT_ITEMS, HUD_WIDTH_ITEMS, LIGHTING_ITEMS, MSAA_ITEMS, PLAYER_COLORS_ITEMS,
    SHADOW_QUALITY_ITEMS, SMOKE_ITEMS, SPEAKER_TYPE_ITEMS, SUN_SHAFTS_ITEMS, TEXT_LANGUAGE_ITEMS,
    TEXTURE_FILTER_ITEMS, WATER_FFT_ITEMS, WATER_REFLECTION_DETAIL_ITEMS, WATER_REFLECTION_ITEMS,
    WATER_REFRACTION_ITEMS, WATER_STYLE_ITEMS, WINDOW_MODE_ITEMS,
};
use crate::graphics_quality;
use crate::import::{import_mod_auto, import_variant};
use crate::options_ini::{options_ini_path, OptionsIni};
use crate::options_tooltips;
use crate::patch;
use crate::scanner::{scan_glm_library, ModEntry, VariantEntry};
use crate::splash;
use crate::theme::{self, LauncherTheme};
use crate::tray::{LauncherTray, TrayAction};
use eframe::egui;
use egui::{ColorImage, RichText, TextureHandle, TextureOptions};
use rfd::FileDialog;
use std::cell::Cell;
use std::collections::{BTreeSet, HashMap, HashSet};
use std::fs;
use std::hash::{Hash, Hasher};
use std::path::{Path, PathBuf};
use std::process::{Child, Command};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::mpsc::{self, Receiver, TryRecvError};
use std::sync::Arc;
use std::thread;
use std::time::Duration;

thread_local! {
    /// Locked body content width for Settings (prevents egui min-size cascade past viewport).
    static SETTINGS_BODY_W: Cell<f32> = const { Cell::new(0.0) };
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum Page {
    Home,
    GameSettings,
    ModSelector,
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum ModTab {
    Mods,
    Patches,
    Addons,
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum SettingsTab {
    Display,
    Graphics,
    Effects,
    Water,
    Audio,
    Controls,
    Interface,
    Network,
    Hotkeys,
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum HotkeyCapture {
    None,
    Command,
    Button,
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum HotkeyActive {
    Commands,
    Buttons,
}

#[derive(Clone)]
enum DeleteTarget {
    Mod { name: String, path: PathBuf },
    Patch { label: String, path: PathBuf },
    Addon { label: String, path: PathBuf },
}

#[derive(Clone)]
enum PendingHotkeyKind {
    Command(HotkeyBinding),
    Button(char),
}

/// Pending hotkey apply blocked by clash with another command, bar button, or fixed bar letter.
#[derive(Clone)]
struct HotkeyConflictPending {
    kind: PendingHotkeyKind,
    command_id: Option<String>,
    button_id: Option<String>,
    chord_label: String,
    owner_names: Vec<String>,
    steal_command_ids: Vec<String>,
    steal_button_ids: Vec<String>,
    on_fixed_key: bool,
}

enum CatalogWorkerMsg {
    Loaded {
        entries: Vec<CatalogEntry>,
        errors: Vec<String>,
    },
    Progress {
        message: String,
        /// `None` = indeterminate (spinner-style / unknown length).
        fraction: Option<f32>,
    },
    Finished(Result<PathBuf, String>),
}

enum PatchWorkerMsg {
    /// Size/hash scan over the full payload (skip files that already match).
    Checking {
        done: usize,
        total: usize,
        file: String,
    },
    /// Copying only files that need an update.
    Updating {
        done: usize,
        total: usize,
        file: String,
    },
    Finished(Result<(), String>),
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum PatchPhase {
    Checking,
    Updating,
}

struct PendingPatch {
    rx: Receiver<PatchWorkerMsg>,
    phase: PatchPhase,
    done: usize,
    total: usize,
    current_file: String,
}

/// Game process watch + optional tray while the launcher window is hidden.
struct RunningGame {
    rx: Receiver<()>,
    tray: Option<LauncherTray>,
}

#[derive(Clone, Copy)]
enum CatalogPhase {
    Loading,
    Ready,
}

/// One catalog card: shared mod/patch/addon name with one or more downloadable versions.
#[derive(Clone)]
struct CatalogRow {
    name: String,
    versions: Vec<CatalogEntry>,
    selected_version: String,
}

struct CatalogDialog {
    kind: CatalogKind,
    parent_mod: Option<String>,
    title: String,
    search: String,
    rows: Vec<CatalogRow>,
    selected: Option<usize>,
    status: String,
    phase: CatalogPhase,
    rx: Receiver<CatalogWorkerMsg>,
    cancel: Arc<AtomicBool>,
}

/// Background catalog fetch for Patches/Addons tabs (install uses PendingInstall).
struct VariantCatalogState {
    parent_mod: String,
    kind: CatalogKind,
    rows: Vec<CatalogRow>,
    status: String,
    phase: CatalogPhase,
    rx: Receiver<CatalogWorkerMsg>,
}

/// In-flight catalog install (Mods banner / Patches·Addons row progress).
struct PendingInstall {
    kind: CatalogKind,
    parent_mod: String,
    entry_name: String,
    version: String,
    banner_url: Option<String>,
    status: String,
    progress_fraction: Option<f32>,
    rx: Receiver<CatalogWorkerMsg>,
    cancel: Arc<AtomicBool>,
}

fn catalog_rows_from_entries(entries: Vec<CatalogEntry>) -> Vec<CatalogRow> {
    let mut rows: Vec<CatalogRow> = Vec::new();
    for entry in entries {
        let name = entry.manifest.name.trim().to_string();
        let version = entry.manifest.version.trim().to_string();
        if let Some(row) = rows
            .iter_mut()
            .find(|r| catalog::names_equal(&r.name, &name))
        {
            let already = row
                .versions
                .iter()
                .any(|v| catalog::names_equal(&v.manifest.version, &version));
            if !already {
                row.versions.push(entry);
            }
        } else {
            rows.push(CatalogRow {
                name: name.clone(),
                selected_version: if version.is_empty() {
                    "Imported".to_string()
                } else {
                    version
                },
                versions: vec![entry],
            });
        }
    }
    for row in &mut rows {
        row.versions.sort_by(|a, b| {
            b.manifest
                .version
                .to_ascii_lowercase()
                .cmp(&a.manifest.version.to_ascii_lowercase())
        });
        if !row
            .versions
            .iter()
            .any(|v| catalog::names_equal(&v.manifest.version, &row.selected_version))
        {
            row.selected_version = row
                .versions
                .first()
                .map(|v| {
                    let ver = v.manifest.version.trim();
                    if ver.is_empty() {
                        "Imported".to_string()
                    } else {
                        ver.to_string()
                    }
                })
                .unwrap_or_else(|| "Imported".to_string());
        }
    }
    rows.sort_by(|a, b| a.name.to_ascii_lowercase().cmp(&b.name.to_ascii_lowercase()));
    rows
}

pub struct GameLauncherApp {
    config: AppConfig,
    mods: Vec<ModEntry>,
    page: Page,
    mod_tab: ModTab,
    settings_tab: SettingsTab,
    selected_mod: Option<String>,
    selected_version: Option<String>,
    selected_patches: BTreeSet<String>,
    selected_addons: BTreeSet<String>,
    status_message: String,
    hero_texture: Option<TextureHandle>,
    hero_source: Option<PathBuf>,
    /// Splash path + version + colors fingerprint so ColorsInformation reapplies on select.
    hero_fingerprint: Option<String>,
    banner_textures: HashMap<String, TextureHandle>,
    /// Remote banner URLs that failed to fetch (skip retry spam).
    banner_failed: HashSet<String>,
    /// Latest catalog manifests by mod name (lowercase) for theme/banner without reinstall.
    catalog_meta_by_mod: HashMap<String, ModificationManifest>,
    launcher_theme: LauncherTheme,
    options_saved: OptionsIni,
    options_draft: OptionsIni,
    /// Keys present in Options.ini before launcher display expansion (lowercased).
    options_file_keys: HashSet<String>,
    hotkeys_saved: HotkeysIni,
    hotkeys_draft: HotkeysIni,
    hotkey_catalog: CommandCatalog,
    hotkey_bar_catalog: CommandBarCatalog,
    hotkey_faction: usize,
    hotkey_object: usize,
    hotkey_cameos: HashMap<String, TextureHandle>,
    selected_hotkey_command: Option<String>,
    selected_hotkey_button: Option<String>,
    selected_hotkey_button_slot: Option<usize>,
    hotkey_capture: HotkeyCapture,
    hotkey_active: HotkeyActive,
    hotkey_hold_candidate: String,
    hotkey_note: String,
    hotkey_conflict: Option<HotkeyConflictPending>,
    delete_target: Option<DeleteTarget>,
    show_about: bool,
    catalog_dialog: Option<CatalogDialog>,
    variant_catalog: Option<VariantCatalogState>,
    pending_install: Option<PendingInstall>,
    /// True when every launcher payload file matches the game directory (size + SHA-256).
    game_patched: bool,
    /// Background Patch job (Home button); progress + result polled each frame.
    pending_patch: Option<PendingPatch>,
    /// Active game process; tray present until exit (or Quit from tray).
    running_game: Option<RunningGame>,
    /// PE bitness of `generals.exe` (`"32bit"` / `"64bit"`), refreshed with the game path.
    game_bit_label: Option<&'static str>,
}

impl GameLauncherApp {
    pub fn new() -> Self {
        let mut app = Self {
            config: AppConfig::load(),
            mods: Vec::new(),
            page: Page::Home,
            mod_tab: ModTab::Mods,
            settings_tab: SettingsTab::Display,
            selected_mod: None,
            selected_version: None,
            selected_patches: BTreeSet::new(),
            selected_addons: BTreeSet::new(),
            status_message: String::new(),
            hero_texture: None,
            hero_source: None,
            hero_fingerprint: None,
            banner_textures: HashMap::new(),
            banner_failed: HashSet::new(),
            catalog_meta_by_mod: HashMap::new(),
            launcher_theme: theme::fallback_theme(),
            options_saved: OptionsIni::default(),
            options_draft: OptionsIni::default(),
            options_file_keys: HashSet::new(),
            hotkeys_saved: HotkeysIni::default(),
            hotkeys_draft: HotkeysIni::default(),
            hotkey_catalog: CommandCatalog::default(),
            hotkey_bar_catalog: CommandBarCatalog::default(),
            hotkey_faction: 0,
            hotkey_object: 0,
            hotkey_cameos: HashMap::new(),
            selected_hotkey_command: None,
            selected_hotkey_button: None,
            selected_hotkey_button_slot: None,
            hotkey_capture: HotkeyCapture::None,
            hotkey_active: HotkeyActive::Commands,
            hotkey_hold_candidate: String::new(),
            hotkey_note: String::new(),
            hotkey_conflict: None,
            delete_target: None,
            show_about: false,
            catalog_dialog: None,
            variant_catalog: None,
            pending_install: None,
            game_patched: false,
            pending_patch: None,
            running_game: None,
            game_bit_label: None,
        };
        app.refresh_game_bit_label();
        app.refresh_scan();
        app.reload_hotkey_catalog();
        app.reload_settings_files();
        app.refresh_patch_status();
        app
    }

    fn refresh_patch_status(&mut self) {
        self.game_patched = self
            .current_game_dir()
            .map(|dir| patch::is_game_patched(dir))
            .unwrap_or(false);
    }

    fn poll_pending_patch(&mut self, ctx: &egui::Context) {
        if self.pending_patch.is_none() {
            return;
        }
        let mut finished: Option<Result<(), String>> = None;
        let mut disconnected = false;
        {
            let pending = self.pending_patch.as_mut().unwrap();
            loop {
                match pending.rx.try_recv() {
                    Ok(PatchWorkerMsg::Checking { done, total, file }) => {
                        pending.phase = PatchPhase::Checking;
                        pending.done = done;
                        pending.total = total;
                        pending.current_file = file;
                        ctx.request_repaint();
                    }
                    Ok(PatchWorkerMsg::Updating { done, total, file }) => {
                        pending.phase = PatchPhase::Updating;
                        pending.done = done;
                        pending.total = total;
                        pending.current_file = file;
                        ctx.request_repaint();
                    }
                    Ok(PatchWorkerMsg::Finished(result)) => {
                        finished = Some(result);
                        break;
                    }
                    Err(TryRecvError::Empty) => {
                        ctx.request_repaint();
                        break;
                    }
                    Err(TryRecvError::Disconnected) => {
                        disconnected = true;
                        break;
                    }
                }
            }
        }
        if disconnected {
            self.pending_patch = None;
            self.status_message = "Patch failed: worker stopped unexpectedly".to_string();
            self.refresh_patch_status();
            return;
        }
        let Some(result) = finished else {
            return;
        };
        self.pending_patch = None;
        match result {
            Ok(()) => {
                // Trust a successful worker run; do not re-hash the whole tree on the UI thread
                // (that hung/crashed the launcher at ~99% after a full copy).
                self.game_patched = true;
                self.status_message = "Game directory patched".to_string();
                self.refresh_game_bit_label();
            }
            Err(err) => {
                self.status_message = format!("Patch failed: {err}");
                self.refresh_patch_status();
                self.refresh_game_bit_label();
            }
        }
        ctx.request_repaint();
    }

    fn patch_game(&mut self) {
        if self.pending_patch.is_some() {
            self.status_message = "Patch already in progress…".to_string();
            return;
        }
        let Some(game_dir) = self.current_game_dir() else {
            self.status_message = "Set a game path first".to_string();
            return;
        };
        self.status_message = format!("Patching {}…", game_dir.display());
        let (tx, rx) = mpsc::channel();
        self.pending_patch = Some(PendingPatch {
            rx,
            phase: PatchPhase::Checking,
            done: 0,
            total: 0,
            current_file: String::new(),
        });
        thread::spawn(move || {
            let check_tx = tx.clone();
            let update_tx = tx.clone();
            let result = patch::patch_game_dir_with_progress_phased(
                &game_dir,
                |done, total, rel| {
                    let _ = check_tx.send(PatchWorkerMsg::Checking {
                        done,
                        total,
                        file: rel.display().to_string(),
                    });
                },
                |done, total, rel| {
                    let _ = update_tx.send(PatchWorkerMsg::Updating {
                        done,
                        total,
                        file: rel.display().to_string(),
                    });
                },
            )
            .map_err(|err| err.to_string());
            let _ = tx.send(PatchWorkerMsg::Finished(result));
        });
    }

    fn show_patch_progress_dialog(&mut self, ctx: &egui::Context) {
        let Some(pending) = self.pending_patch.as_ref() else {
            return;
        };
        let theme = self.launcher_theme.clone();
        let done = pending.done;
        let total = pending.total;
        let current = pending.current_file.clone();
        let fraction = if total > 0 {
            done as f32 / total as f32
        } else {
            0.0
        };
        let label = match pending.phase {
            PatchPhase::Checking if total == 0 => "Checking which files need updating…".to_string(),
            PatchPhase::Checking => format!("Checking files… {done} / {total}"),
            PatchPhase::Updating if total == 0 => "Already up to date".to_string(),
            PatchPhase::Updating => format!("Updating files… {done} / {total}"),
        };

        egui::Window::new("Patching game")
            .title_bar(false)
            .collapsible(false)
            .resizable(false)
            .anchor(egui::Align2::CENTER_CENTER, [0.0, 0.0])
            .frame(theme::content_overlay_frame(&theme))
            .min_width(420.0)
            .show(ctx, |ui| {
                ui.set_min_width(396.0);
                ui.label(
                    RichText::new("Patching game")
                        .strong()
                        .color(egui::Color32::WHITE)
                        .size(16.0),
                );
                ui.add_space(4.0);
                ui.label(RichText::new(&label).color(theme.glow).size(13.0));
                ui.add_space(10.0);
                paint_catalog_progress(ui, &theme, fraction, true);
                ui.add_space(8.0);
                let file_line = if current.is_empty() {
                    "Collecting payload…".to_string()
                } else {
                    current
                };
                ui.label(
                    RichText::new(file_line)
                        .color(egui::Color32::from_rgb(160, 168, 180))
                        .size(12.0),
                );
            });
    }

    fn open_catalog_dialog(&mut self, kind: CatalogKind) {
        if self.pending_install.is_some() {
            self.status_message = "A catalog download is already in progress".to_string();
            return;
        }
        if matches!(kind, CatalogKind::Patches | CatalogKind::Addons) && self.selected_mod.is_none()
        {
            self.status_message = "Select a mod before adding patches or addons".to_string();
            return;
        }
        let parent_mod = self.selected_mod.clone();
        let title = match kind {
            CatalogKind::Mods => "Add Mod from catalog".to_string(),
            CatalogKind::Patches => format!(
                "Add Patch for {}",
                parent_mod.as_deref().unwrap_or("…")
            ),
            CatalogKind::Addons => format!(
                "Add Addon for {}",
                parent_mod.as_deref().unwrap_or("…")
            ),
        };
        let (tx, rx) = mpsc::channel();
        let cancel = Arc::new(AtomicBool::new(false));
        let selected_for_load = parent_mod.clone();
        thread::spawn(move || {
            let result = catalog::load_catalog_entries(kind, selected_for_load.as_deref());
            let _ = match result {
                Ok((entries, errors)) => tx.send(CatalogWorkerMsg::Loaded { entries, errors }),
                Err(err) => tx.send(CatalogWorkerMsg::Finished(Err(err.to_string()))),
            };
        });
        self.catalog_dialog = Some(CatalogDialog {
            kind,
            parent_mod,
            title,
            search: String::new(),
            rows: Vec::new(),
            selected: None,
            status: "Loading GenLauncher catalog…".to_string(),
            phase: CatalogPhase::Loading,
            rx,
            cancel,
        });
    }

    fn poll_catalog_dialog(&mut self, ctx: &egui::Context) {
        let mut cache_manifests: Vec<ModificationManifest> = Vec::new();

        {
            let Some(dialog) = self.catalog_dialog.as_mut() else {
                return;
            };

            loop {
                match dialog.rx.try_recv() {
                    Ok(CatalogWorkerMsg::Loaded { entries, errors }) => {
                        let version_count = entries.len();
                        if matches!(dialog.kind, CatalogKind::Mods) {
                            cache_manifests.extend(entries.iter().map(|e| e.manifest.clone()));
                        }
                        dialog.rows = catalog_rows_from_entries(entries);
                        let count = dialog.rows.len();
                        dialog.selected = None;
                        dialog.phase = CatalogPhase::Ready;
                        if count == 0 {
                            dialog.status = if errors.is_empty() {
                                "No catalog entries found.".to_string()
                            } else {
                                format!(
                                    "No usable entries ({} fetch error{}).",
                                    errors.len(),
                                    if errors.len() == 1 { "" } else { "s" }
                                )
                            };
                        } else if errors.is_empty() {
                            dialog.status = format!(
                                "Loaded {count} item{} ({version_count} version{})",
                                if count == 1 { "" } else { "s" },
                                if version_count == 1 { "" } else { "s" }
                            );
                        } else {
                            dialog.status = format!(
                                "Loaded {count} item{}; skipped {} broken link{}",
                                if count == 1 { "" } else { "s" },
                                errors.len(),
                                if errors.len() == 1 { "" } else { "s" }
                            );
                        }
                    }
                    Ok(CatalogWorkerMsg::Progress { .. }) => {}
                    Ok(CatalogWorkerMsg::Finished(Ok(_))) => {}
                    Ok(CatalogWorkerMsg::Finished(Err(err))) => {
                        if matches!(dialog.phase, CatalogPhase::Loading) {
                            dialog.status = err;
                            dialog.phase = CatalogPhase::Ready;
                        }
                    }
                    Err(TryRecvError::Empty) => break,
                    Err(TryRecvError::Disconnected) => {
                        if matches!(dialog.phase, CatalogPhase::Loading) {
                            dialog.status = "Catalog worker stopped unexpectedly.".to_string();
                            dialog.phase = CatalogPhase::Ready;
                        }
                        break;
                    }
                }
            }

            if matches!(dialog.phase, CatalogPhase::Loading) {
                ctx.request_repaint();
            }
        }

        for manifest in cache_manifests {
            let key = manifest.name.trim().to_ascii_lowercase();
            if !key.is_empty() {
                self.catalog_meta_by_mod.insert(key, manifest);
            }
        }
    }

    fn poll_pending_install(&mut self, ctx: &egui::Context) {
        let mut finished_ok: Option<PathBuf> = None;
        let mut finished_err: Option<String> = None;
        let mut canceled = false;

        {
            let Some(pending) = self.pending_install.as_mut() else {
                return;
            };

            loop {
                match pending.rx.try_recv() {
                    Ok(CatalogWorkerMsg::Loaded { .. }) => {}
                    Ok(CatalogWorkerMsg::Progress { message, fraction }) => {
                        pending.status = message;
                        pending.progress_fraction = fraction;
                    }
                    Ok(CatalogWorkerMsg::Finished(Ok(path))) => {
                        finished_ok = Some(path);
                    }
                    Ok(CatalogWorkerMsg::Finished(Err(err))) => {
                        if err.to_ascii_lowercase().contains("cancel") {
                            canceled = true;
                        } else {
                            finished_err = Some(err);
                        }
                    }
                    Err(TryRecvError::Empty) => break,
                    Err(TryRecvError::Disconnected) => {
                        finished_err =
                            Some("Catalog install worker stopped unexpectedly.".to_string());
                        break;
                    }
                }
            }
            ctx.request_repaint();
        }

        if let Some(path) = finished_ok {
            let kind = self.pending_install.as_ref().map(|p| p.kind);
            let parent = self
                .pending_install
                .as_ref()
                .map(|p| p.parent_mod.clone());
            self.status_message = format!("Installed to {}", path.display());
            self.pending_install = None;
            self.refresh_scan();
            if matches!(kind, Some(CatalogKind::Patches) | Some(CatalogKind::Addons)) {
                if let Some(parent_mod) = parent {
                    if let Some(k) = kind {
                        self.start_variant_catalog_fetch(k, parent_mod);
                    }
                }
            }
            return;
        }
        if canceled {
            self.status_message = "Download canceled".to_string();
            self.pending_install = None;
            return;
        }
        if let Some(err) = finished_err {
            self.status_message = err;
            self.pending_install = None;
        }
    }

    fn start_catalog_install(&mut self, index: usize) {
        if self.pending_install.is_some() {
            self.status_message = "A catalog download is already in progress".to_string();
            return;
        }
        let Some(dialog) = self.catalog_dialog.as_ref() else {
            return;
        };
        let Some(row) = dialog.rows.get(index) else {
            return;
        };
        let selected_ver = row.selected_version.clone();
        let Some(entry) = row
            .versions
            .iter()
            .find(|v| catalog::names_equal(&v.manifest.version, &selected_ver))
            .cloned()
            .or_else(|| row.versions.first().cloned())
        else {
            return;
        };

        let kind = dialog.kind;
        let parent_mod = dialog
            .parent_mod
            .clone()
            .unwrap_or_else(|| entry.manifest.name.trim().to_string());
        let entry_name = entry.manifest.name.trim().to_string();
        let version = {
            let ver = entry.manifest.version.trim();
            if ver.is_empty() {
                "Imported".to_string()
            } else {
                ver.to_string()
            }
        };
        let banner_url = entry.manifest.ui_image_url().map(str::to_string);
        let label = entry.label();

        let (tx, rx) = mpsc::channel();
        let cancel = Arc::new(AtomicBool::new(false));
        let mods_root = PathBuf::from(&self.config.glm_library);
        let cancel_flag = Arc::clone(&cancel);
        let progress_tx = tx.clone();
        let parent_for_req = dialog.parent_mod.clone();
        thread::spawn(move || {
            let req = InstallRequest {
                entry,
                kind,
                parent_mod: parent_for_req,
                mods_root,
            };
            let result = download::install_catalog_entry(
                &req,
                &cancel_flag,
                Box::new(move |msg, fraction| {
                    let _ = progress_tx.send(CatalogWorkerMsg::Progress {
                        message: msg.to_string(),
                        fraction,
                    });
                }),
            );
            let _ = tx.send(CatalogWorkerMsg::Finished(
                result.map_err(|e| e.to_string()),
            ));
        });

        self.pending_install = Some(PendingInstall {
            kind,
            parent_mod,
            entry_name,
            version,
            banner_url,
            status: format!("Installing {label}…"),
            progress_fraction: Some(0.0),
            rx,
            cancel,
        });
        self.catalog_dialog = None;
        self.page = Page::ModSelector;
        self.mod_tab = ModTab::Mods;
        self.status_message = format!("Downloading {label}…");
    }

    fn variant_catalog_loading_status(kind: CatalogKind) -> String {
        match kind {
            CatalogKind::Patches => "Loading GenLauncher patches…".to_string(),
            CatalogKind::Addons => "Loading GenLauncher addons…".to_string(),
            CatalogKind::Mods => "Loading GenLauncher catalog…".to_string(),
        }
    }

    fn empty_variant_catalog_status(kind: CatalogKind, parent_mod: &str) -> String {
        match kind {
            CatalogKind::Patches => format!("No patches in catalog for {parent_mod}."),
            CatalogKind::Addons => format!("No addons in catalog for {parent_mod}."),
            CatalogKind::Mods => "No catalog entries found.".to_string(),
        }
    }

    fn variant_catalog_matches(&self, kind: CatalogKind, parent_mod: &str) -> bool {
        self.variant_catalog.as_ref().is_some_and(|v| {
            v.kind == kind && catalog::names_equal(&v.parent_mod, parent_mod)
        })
    }

    fn start_variant_catalog_fetch(&mut self, kind: CatalogKind, parent_mod: String) {
        let (tx, rx) = mpsc::channel();
        let load_mod = parent_mod.clone();
        let status = Self::variant_catalog_loading_status(kind);
        thread::spawn(move || {
            let result = catalog::load_catalog_entries(kind, Some(load_mod.as_str()));
            let _ = match result {
                Ok((entries, errors)) => tx.send(CatalogWorkerMsg::Loaded { entries, errors }),
                Err(err) => tx.send(CatalogWorkerMsg::Finished(Err(err.to_string()))),
            };
        });
        self.variant_catalog = Some(VariantCatalogState {
            parent_mod,
            kind,
            rows: Vec::new(),
            status,
            phase: CatalogPhase::Loading,
            rx,
        });
    }

    fn ensure_variant_catalog_fetch(&mut self, kind: CatalogKind) {
        let Some(parent_mod) = self.selected_mod.clone() else {
            self.variant_catalog = None;
            return;
        };
        if self.variant_catalog_matches(kind, &parent_mod) {
            return;
        }
        self.start_variant_catalog_fetch(kind, parent_mod);
    }

    fn poll_variant_catalog(&mut self, ctx: &egui::Context) {
        let Some(state) = self.variant_catalog.as_mut() else {
            return;
        };

        loop {
            match state.rx.try_recv() {
                Ok(CatalogWorkerMsg::Loaded { entries, errors }) => {
                    let version_count = entries.len();
                    state.rows = catalog_rows_from_entries(entries);
                    let count = state.rows.len();
                    state.phase = CatalogPhase::Ready;
                    if count == 0 {
                        state.status = if errors.is_empty() {
                            Self::empty_variant_catalog_status(state.kind, &state.parent_mod)
                        } else {
                            format!(
                                "No usable entries ({} fetch error{}).",
                                errors.len(),
                                if errors.len() == 1 { "" } else { "s" }
                            )
                        };
                    } else if errors.is_empty() {
                        state.status = format!(
                            "Loaded {count} catalog item{} ({version_count} version{})",
                            if count == 1 { "" } else { "s" },
                            if version_count == 1 { "" } else { "s" }
                        );
                    } else {
                        state.status = format!(
                            "Loaded {count} catalog item{}; skipped {} broken link{}",
                            if count == 1 { "" } else { "s" },
                            errors.len(),
                            if errors.len() == 1 { "" } else { "s" }
                        );
                    }
                }
                Ok(CatalogWorkerMsg::Progress { .. }) => {}
                Ok(CatalogWorkerMsg::Finished(Ok(_))) => {}
                Ok(CatalogWorkerMsg::Finished(Err(err))) => {
                    if matches!(state.phase, CatalogPhase::Loading) {
                        state.status = err;
                        state.phase = CatalogPhase::Ready;
                        state.rows.clear();
                    }
                }
                Err(TryRecvError::Empty) => break,
                Err(TryRecvError::Disconnected) => {
                    if matches!(state.phase, CatalogPhase::Loading) {
                        state.status = "Catalog worker stopped unexpectedly.".to_string();
                        state.phase = CatalogPhase::Ready;
                    }
                    break;
                }
            }
        }

        if matches!(state.phase, CatalogPhase::Loading) {
            ctx.request_repaint();
        }
    }

    fn start_variant_catalog_install(&mut self, row_index: usize) {
        if self.pending_install.is_some() {
            self.status_message = "A catalog download is already in progress".to_string();
            return;
        }
        let Some(state) = self.variant_catalog.as_ref() else {
            return;
        };
        let Some(row) = state.rows.get(row_index) else {
            return;
        };
        let selected_ver = row.selected_version.clone();
        let Some(entry) = row
            .versions
            .iter()
            .find(|v| catalog::names_equal(&v.manifest.version, &selected_ver))
            .cloned()
            .or_else(|| row.versions.first().cloned())
        else {
            return;
        };

        let kind = state.kind;
        let parent_mod = state.parent_mod.clone();
        let entry_name = entry.manifest.name.trim().to_string();
        let version = {
            let ver = entry.manifest.version.trim();
            if ver.is_empty() {
                "Imported".to_string()
            } else {
                ver.to_string()
            }
        };
        let banner_url = entry.manifest.ui_image_url().map(str::to_string);
        let label = entry.label();

        let (tx, rx) = mpsc::channel();
        let cancel = Arc::new(AtomicBool::new(false));
        let mods_root = PathBuf::from(&self.config.glm_library);
        let cancel_flag = Arc::clone(&cancel);
        let progress_tx = tx.clone();
        let parent_for_req = parent_mod.clone();
        thread::spawn(move || {
            let req = InstallRequest {
                entry,
                kind,
                parent_mod: Some(parent_for_req),
                mods_root,
            };
            let result = download::install_catalog_entry(
                &req,
                &cancel_flag,
                Box::new(move |msg, fraction| {
                    let _ = progress_tx.send(CatalogWorkerMsg::Progress {
                        message: msg.to_string(),
                        fraction,
                    });
                }),
            );
            let _ = tx.send(CatalogWorkerMsg::Finished(
                result.map_err(|e| e.to_string()),
            ));
        });

        self.pending_install = Some(PendingInstall {
            kind,
            parent_mod,
            entry_name,
            version,
            banner_url,
            status: format!("Installing {label}…"),
            progress_fraction: Some(0.0),
            rx,
            cancel,
        });
        self.status_message = format!("Downloading {label}…");
    }

    fn show_catalog_dialog(&mut self, ctx: &egui::Context) {
        self.poll_catalog_dialog(ctx);
        if self.catalog_dialog.is_none() {
            return;
        }

        let theme = self.launcher_theme.clone();
        let mut close = false;
        let mut add_index: Option<usize> = None;
        let mut preview_theme_index: Option<usize> = None;
        let mut banner_textures = std::mem::take(&mut self.banner_textures);
        let mut banner_failed = std::mem::take(&mut self.banner_failed);
        let install_busy = self.pending_install.is_some();

        {
            let dialog = self.catalog_dialog.as_mut().unwrap();
            let title = dialog.title.clone();
            let busy = matches!(dialog.phase, CatalogPhase::Loading) || install_busy;
            let can_add = !busy && dialog.selected.is_some();

            egui::Window::new(title)
                .collapsible(false)
                .resizable(true)
                .default_size([540.0, 460.0])
                .min_size([420.0, 320.0])
                .anchor(egui::Align2::CENTER_CENTER, [0.0, 0.0])
                .frame(theme::content_overlay_frame(&theme))
                .show(ctx, |ui| {
                    // Status strip (glow, matches Settings/Mod Selector status tone)
                    ui.label(
                        RichText::new(dialog.status.clone())
                            .color(theme.glow)
                            .size(12.0),
                    );
                    if matches!(dialog.phase, CatalogPhase::Loading) {
                        ui.add_space(6.0);
                        let t = ui.input(|i| i.time) as f32;
                        let shown = 0.15 + 0.35 * (t * 2.0).sin().abs();
                        paint_catalog_progress(ui, &theme, shown, false);
                        ui.ctx().request_repaint();
                    }
                    ui.add_space(8.0);

                    // Search chrome — same bordered fill as version combo row
                    ui.add_enabled_ui(!busy, |ui| {
                        theme::version_chrome_frame(&theme).show(ui, |ui| {
                            ui.horizontal(|ui| {
                                ui.label(
                                    RichText::new("Search")
                                        .color(egui::Color32::from_rgb(160, 168, 180))
                                        .size(12.0),
                                );
                                ui.add(
                                    egui::TextEdit::singleline(&mut dialog.search)
                                        .desired_width(ui.available_width().max(120.0))
                                        .hint_text("Filter by name…"),
                                );
                            });
                        });
                    });
                    ui.add_space(8.0);

                    let search = dialog.search.trim().to_ascii_lowercase();
                    let filtered: Vec<usize> = dialog
                        .rows
                        .iter()
                        .enumerate()
                        .filter(|(_, row)| {
                            search.is_empty()
                                || row.name.to_ascii_lowercase().contains(&search)
                                || row
                                    .versions
                                    .iter()
                                    .any(|v| v.label().to_ascii_lowercase().contains(&search))
                        })
                        .map(|(i, _)| i)
                        .collect();

                    // Card list — Mod Selector accent group + version combo chrome
                    let list_h = (ui.available_height() - 48.0).max(160.0);
                    egui::ScrollArea::vertical()
                        .id_salt("catalog-dialog-scroll")
                        .max_height(list_h)
                        .auto_shrink([false, false])
                        .show(ui, |ui| {
                            ui.set_min_width(ui.available_width());
                            if filtered.is_empty() && matches!(dialog.phase, CatalogPhase::Ready) {
                                theme::accent_group_frame(&theme).show(ui, |ui| {
                                    ui.label(
                                        RichText::new("Nothing to show.")
                                            .color(egui::Color32::from_rgb(160, 168, 180)),
                                    );
                                });
                            }
                            for index in filtered {
                                let selected = dialog.selected == Some(index);
                                let title_color = if selected {
                                    theme.glow
                                } else {
                                    egui::Color32::WHITE
                                };
                                let mut row_clicked = false;
                                let mut row_double = false;
                                let mut version_changed = false;

                                let name = dialog.rows[index].name.clone();
                                let latest = dialog.rows[index]
                                    .versions
                                    .first()
                                    .map(|v| {
                                        let ver = v.manifest.version.trim();
                                        if ver.is_empty() {
                                            "—".to_string()
                                        } else {
                                            ver.to_string()
                                        }
                                    })
                                    .unwrap_or_else(|| "—".to_string());
                                let version_labels: Vec<String> = dialog.rows[index]
                                    .versions
                                    .iter()
                                    .map(|v| {
                                        let ver = v.manifest.version.trim();
                                        if ver.is_empty() {
                                            "Imported".to_string()
                                        } else {
                                            ver.to_string()
                                        }
                                    })
                                    .collect();
                                let ui_image_url = dialog.rows[index]
                                    .versions
                                    .iter()
                                    .find(|v| {
                                        catalog::names_equal(
                                            &v.manifest.version,
                                            &dialog.rows[index].selected_version,
                                        )
                                    })
                                    .or_else(|| dialog.rows[index].versions.first())
                                    .and_then(|v| {
                                        v.manifest.ui_image_url().map(str::to_string)
                                    });

                                let frame_inner = theme::accent_group_frame_selected(
                                    &theme, selected,
                                )
                                .show(ui, |ui| {
                                    ui.set_min_width(ui.available_width());
                                    let row_w = ui.available_width();
                                    let (row_rect, row_resp) = ui.allocate_exact_size(
                                        egui::vec2(row_w, 48.0),
                                        egui::Sense::click(),
                                    );
                                    ui.scope_builder(
                                        egui::UiBuilder::new().max_rect(row_rect),
                                        |ui| {
                                            ui.horizontal_top(|ui| {
                                                ui.vertical(|ui| {
                                                    ui.label(
                                                        RichText::new(&name)
                                                            .strong()
                                                            .color(title_color)
                                                            .size(14.0),
                                                    );
                                                    ui.label(
                                                        RichText::new(format!(
                                                            "Latest Version: {latest}"
                                                        ))
                                                        .color(egui::Color32::from_rgb(
                                                            160, 168, 180,
                                                        ))
                                                        .size(12.0),
                                                    );
                                                });
                                                ui.with_layout(
                                                    egui::Layout::right_to_left(
                                                        egui::Align::TOP,
                                                    ),
                                                    |ui| {
                                                        theme::version_chrome_frame(&theme)
                                                            .show(ui, |ui| {
                                                                ui.add_enabled_ui(!busy, |ui| {
                                                                    ui.horizontal(|ui| {
                                                                        ui.set_min_width(200.0);
                                                                        let row = &mut dialog
                                                                            .rows[index];
                                                                        let before = row
                                                                            .selected_version
                                                                            .clone();
                                                                        egui::ComboBox::from_id_salt(
                                                                            format!(
                                                                                "catalog-version-{index}-{}",
                                                                                row.name
                                                                            ),
                                                                        )
                                                                        .selected_text(
                                                                            row.selected_version
                                                                                .clone(),
                                                                        )
                                                                        .width(170.0)
                                                                        .show_ui(ui, |ui| {
                                                                            for label in
                                                                                &version_labels
                                                                            {
                                                                                ui.selectable_value(
                                                                                    &mut row
                                                                                        .selected_version,
                                                                                    label.clone(),
                                                                                    label.clone(),
                                                                                );
                                                                            }
                                                                        });
                                                                        if row.selected_version
                                                                            != before
                                                                        {
                                                                            version_changed =
                                                                                true;
                                                                        }
                                                                        let (
                                                                            chevron_rect,
                                                                            _,
                                                                        ) = ui
                                                                            .allocate_exact_size(
                                                                                egui::vec2(
                                                                                    14.0, 18.0,
                                                                                ),
                                                                                egui::Sense::hover(
                                                                                ),
                                                                            );
                                                                        theme::paint_chevron_down(
                                                                            ui.painter(),
                                                                            chevron_rect
                                                                                .center(),
                                                                            theme.accent,
                                                                        );
                                                                    });
                                                                });
                                                            });
                                                    },
                                                );
                                            });
                                        },
                                    );
                                    if row_resp.clicked() {
                                        row_clicked = true;
                                    }
                                    if row_resp.double_clicked() {
                                        row_double = true;
                                    }

                                    if let Some(url) = ui_image_url.as_deref() {
                                        ui.add_space(6.0);
                                        let key = format!("catalog::{name}::{url}");
                                        let banner_tex = banner_texture_from_url_cache(
                                            ui.ctx(),
                                            &mut banner_textures,
                                            &mut banner_failed,
                                            &key,
                                            url,
                                        );
                                        let banner_w = ui.available_width();
                                        let banner_h = banner_tex
                                            .as_ref()
                                            .map(|tex| {
                                                let size = tex.size_vec2();
                                                if size.y > 0.0 {
                                                    theme::banner_height_for_aspect(
                                                        banner_w,
                                                        size.x / size.y,
                                                    )
                                                } else {
                                                    theme::banner_height_fallback(banner_w)
                                                }
                                            })
                                            .unwrap_or_else(|| {
                                                theme::banner_height_fallback(banner_w)
                                            });
                                        let (banner_rect, banner_resp) = ui.allocate_exact_size(
                                            egui::vec2(banner_w, banner_h),
                                            egui::Sense::click(),
                                        );
                                        ui.painter().rect_filled(
                                            banner_rect,
                                            0.0,
                                            egui::Color32::from_rgb(6, 8, 12),
                                        );
                                        if let Some(tex) = banner_tex.as_ref() {
                                            theme::paint_hero_cover(
                                                ui.painter(),
                                                tex,
                                                banner_rect.shrink(1.0),
                                            );
                                        }
                                        if banner_resp.clicked() {
                                            row_clicked = true;
                                        }
                                        if banner_resp.double_clicked() {
                                            row_double = true;
                                        }
                                    }
                                });
                                let _ = frame_inner;
                                if version_changed {
                                    row_clicked = true;
                                }

                                if row_clicked && !busy {
                                    dialog.selected = Some(index);
                                    preview_theme_index = Some(index);
                                }
                                if row_double && !busy {
                                    add_index = Some(index);
                                }
                                ui.add_space(6.0);
                            }
                        });

                    ui.add_space(10.0);
                    // Footer — right-aligned compact accent buttons (Mod Selector ADD row)
                    ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                        if ui
                            .add(theme::accent_button_compact("Close", &theme, 90.0))
                            .clicked()
                        {
                            close = true;
                        }
                        ui.add_space(theme::BUTTON_ROW_GAP);
                        ui.add_enabled_ui(can_add, |ui| {
                            if ui
                                .add(theme::accent_button_compact("Add", &theme, 90.0))
                                .clicked()
                            {
                                add_index = dialog.selected;
                            }
                        });
                    });
                });
        }

        self.banner_textures = banner_textures;
        self.banner_failed = banner_failed;

        if let Some(index) = preview_theme_index {
            self.apply_catalog_row_theme(ctx, index);
        }

        if close {
            if let Some(dialog) = &self.catalog_dialog {
                dialog.cancel.store(true, Ordering::Relaxed);
            }
            self.catalog_dialog = None;
            self.hero_fingerprint = None;
        } else if let Some(index) = add_index {
            self.start_catalog_install(index);
        }
    }

    fn apply_catalog_row_theme(&mut self, ctx: &egui::Context, index: usize) {
        let Some(dialog) = self.catalog_dialog.as_ref() else {
            return;
        };
        let Some(row) = dialog.rows.get(index) else {
            return;
        };
        let entry = row
            .versions
            .iter()
            .find(|v| catalog::names_equal(&v.manifest.version, &row.selected_version))
            .or_else(|| row.versions.first());
        let Some(entry) = entry else {
            return;
        };
        if let Some(colors) = entry.manifest.colors_information.as_ref() {
            if let Some(next) = theme::theme_from_colors_information(colors) {
                self.launcher_theme = next;
                theme::apply_visuals(ctx, &self.launcher_theme);
                self.hero_fingerprint = None;
            }
        }
    }

    fn refresh_scan(&mut self) {
        let glm_path = PathBuf::from(self.config.glm_library.clone());
        match scan_glm_library(&glm_path) {
            Ok(scanned) => {
                self.mods = scanned;
                self.restore_last_selection();
                self.status_message = format!("Scanned {} mods", self.mods.len());
            }
            Err(err) => {
                self.mods.clear();
                self.selected_mod = None;
                self.selected_version = None;
                self.selected_patches.clear();
                self.selected_addons.clear();
                self.status_message = format!("Scan failed: {err}");
            }
        }
    }

    fn restore_last_selection(&mut self) {
        self.selected_mod = self
            .config
            .last_mod
            .as_ref()
            .filter(|name| self.mods.iter().any(|m| &m.name == *name))
            .cloned();
        self.load_selection_for_current_mod();
    }

    fn save_current_selection(&mut self) {
        if let Some(mod_name) = self.selected_mod.clone() {
            self.config.last_mod = Some(mod_name.clone());
            self.config.selections.insert(
                mod_name,
                ModSelection {
                    version: self.selected_version.clone(),
                    patches: self.selected_patches.iter().cloned().collect(),
                    addons: self.selected_addons.iter().cloned().collect(),
                },
            );
        } else {
            self.config.last_mod = None;
        }
    }

    fn load_selection_for_current_mod(&mut self) {
        self.selected_patches.clear();
        self.selected_addons.clear();

        let Some(mod_entry) = self.current_mod().cloned() else {
            self.selected_version = None;
            if self.mod_tab != ModTab::Mods {
                self.mod_tab = ModTab::Mods;
            }
            return;
        };

        let saved = self
            .selected_mod
            .as_ref()
            .and_then(|name| self.config.selections.get(name))
            .cloned();

        self.selected_version = saved
            .as_ref()
            .and_then(|s| s.version.clone())
            .filter(|v| mod_entry.versions.iter().any(|entry| entry.name == *v))
            .or_else(|| mod_entry.versions.first().map(|v| v.name.clone()));

        if let Some(saved) = &saved {
            for patch in &saved.patches {
                if mod_entry.patches.iter().any(|p| p.id() == *patch) {
                    self.selected_patches.insert(patch.clone());
                }
            }
            for addon in &saved.addons {
                if mod_entry.addons.iter().any(|a| a.id() == *addon) {
                    self.selected_addons.insert(addon.clone());
                }
            }
        }
    }

    fn current_mod(&self) -> Option<&ModEntry> {
        let mod_name = self.selected_mod.as_ref()?;
        self.mods.iter().find(|m| &m.name == mod_name)
    }

    fn selected_version_path(&self) -> Option<&Path> {
        let mod_entry = self.current_mod()?;
        let version_name = self.selected_version.as_ref()?;
        mod_entry
            .versions
            .iter()
            .find(|v| &v.name == version_name)
            .map(|v| v.path.as_path())
    }

    fn selected_variants<'a>(
        &'a self,
        variants: &'a [VariantEntry],
        selected: &BTreeSet<String>,
    ) -> Vec<&'a VariantEntry> {
        variants
            .iter()
            .filter(|v| selected.contains(&v.id()))
            .collect::<Vec<_>>()
    }

    fn current_game_dir(&self) -> Option<PathBuf> {
        PathBuf::from(&self.config.generals_exe)
            .parent()
            .map(Path::to_path_buf)
    }

    /// Mod title + version when a stack is selected; `None` for retail.
    fn mod_meta_label(&self) -> Option<String> {
        match (&self.selected_mod, &self.selected_version) {
            (Some(mod_name), Some(version)) => Some(format!("{mod_name} · {version}")),
            _ => None,
        }
    }

    fn refresh_game_bit_label(&mut self) {
        self.game_bit_label = exe_arch::pe_bit_label(&self.config.generals_exe);
    }

    fn game_meta_label(&self) -> String {
        match self.game_bit_label {
            Some(bits) => format!("{} {bits}", theme::GAME_RELEASE_VERSION),
            None => theme::GAME_RELEASE_VERSION.to_string(),
        }
    }

    fn window_mode_label(mode: WindowMode) -> &'static str {
        match mode {
            WindowMode::Fullscreen => "Full Screen",
            WindowMode::Windowed => "Windowed",
            WindowMode::Borderless => "Borderless",
        }
    }

    fn cycle_window_mode(mode: WindowMode) -> WindowMode {
        match mode {
            WindowMode::Fullscreen => WindowMode::Windowed,
            WindowMode::Windowed => WindowMode::Borderless,
            WindowMode::Borderless => WindowMode::Fullscreen,
        }
    }

    fn open_game_path_picker(&mut self) {
        let picked = FileDialog::new()
            .add_filter("Generals executable", &["exe"])
            .set_title("Select generals.exe")
            .pick_file();
        let Some(path) = picked else {
            return;
        };

        let valid_name = path
            .file_name()
            .and_then(|n| n.to_str())
            .map(|n| n.eq_ignore_ascii_case("generals.exe"))
            .unwrap_or(false);
        if !valid_name {
            self.status_message = "Pick generals.exe only".to_string();
            return;
        }

        let mods_path = mods_library_path(&path);
        self.config.generals_exe = path.display().to_string();
        self.config.glm_library = mods_path.display().to_string();
        let _ = fs::create_dir_all(&mods_path);
        self.refresh_game_bit_label();
        self.refresh_scan();
        self.reload_hotkey_catalog();
        self.reload_settings_files();
        self.refresh_patch_status();
        match self.config.save() {
            Ok(()) => {
                self.status_message = format!("Game path set to {}", path.display());
                self.hero_source = None;
            }
            Err(err) => {
                self.status_message = format!("Game path changed, but config save failed: {err}");
            }
        }
    }

    fn resolve_mod_manifest(
        &self,
        version_path: Option<&Path>,
        mod_name: Option<&str>,
    ) -> Option<ModificationManifest> {
        if let Some(path) = version_path {
            if let Some(manifest) = catalog::load_installed_manifest(path) {
                return Some(manifest);
            }
        }
        let name = mod_name?.trim();
        if name.is_empty() {
            return None;
        }
        self.catalog_meta_by_mod
            .get(&name.to_ascii_lowercase())
            .cloned()
    }

    fn refresh_hero_texture(&mut self, ctx: &egui::Context) {
        let Some(game_dir) = self.current_game_dir() else {
            if self.hero_source.is_some() || self.hero_texture.is_some() {
                self.hero_source = None;
                self.hero_fingerprint = None;
                self.hero_texture = None;
                self.reset_launcher_theme(ctx);
            }
            return;
        };
        let selected_version = self.selected_version_path().map(Path::to_path_buf);
        let mod_name = self.selected_mod.clone();
        let manifest =
            self.resolve_mod_manifest(selected_version.as_deref(), mod_name.as_deref());
        let source = splash::resolve_splash(&game_dir, selected_version.as_deref());
        let colors_key = manifest
            .as_ref()
            .and_then(|m| m.colors_information.as_ref())
            .map(|c| {
                format!(
                    "{}|{}|{}",
                    c.border_color, c.active_color, c.background_image_link
                )
            })
            .unwrap_or_default();
        let ui_image_key = manifest
            .as_ref()
            .and_then(|m| m.ui_image_url())
            .unwrap_or_default();
        let fingerprint = format!(
            "{}::{}::{}::{}",
            source
                .as_ref()
                .map(|p| p.display().to_string())
                .unwrap_or_default(),
            selected_version
                .as_ref()
                .map(|p| p.display().to_string())
                .unwrap_or_default(),
            colors_key,
            ui_image_key
        );
        if self.hero_fingerprint.as_ref() == Some(&fingerprint) {
            return;
        }
        self.hero_fingerprint = Some(fingerprint);
        self.hero_source = source.clone();

        let colors_theme = manifest
            .as_ref()
            .and_then(|m| m.colors_information.as_ref())
            .and_then(theme::theme_from_colors_information);

        let ui_theme = manifest
            .as_ref()
            .and_then(|m| m.ui_image_url().or_else(|| m.background_image_url()))
            .and_then(load_remote_image_cached)
            .map(|img| theme::sample_from_image(&img));

        if let Some(source) = source {
            match splash::load_hero_splash(&source) {
                Ok(image) => {
                    let sampled = theme::sample_from_image(&image);
                    self.launcher_theme = colors_theme.clone().unwrap_or_else(|| {
                        theme::prefer_vivid_theme(sampled, ui_theme.clone())
                    });
                    theme::apply_visuals(ctx, &self.launcher_theme);
                    let color = dynamic_image_to_color_image(image);
                    self.hero_texture = Some(ctx.load_texture(
                        format!("hero-{}", source.display()),
                        color,
                        TextureOptions::LINEAR,
                    ));
                    return;
                }
                Err(_) => {
                    self.hero_texture = None;
                }
            }
        } else {
            self.hero_texture = None;
        }

        if let Some(next) = colors_theme.or(ui_theme) {
            self.launcher_theme = next;
            theme::apply_visuals(ctx, &self.launcher_theme);
            return;
        }

        self.reset_launcher_theme(ctx);
    }

    fn reset_launcher_theme(&mut self, ctx: &egui::Context) {
        self.launcher_theme = theme::fallback_theme();
        theme::apply_visuals(ctx, &self.launcher_theme);
    }

    fn launch_game(&mut self, ctx: &egui::Context) {
        if self.running_game.is_some() {
            self.status_message = "Game is already running".to_string();
            return;
        }

        let exe = PathBuf::from(self.config.generals_exe.clone());
        let Some(working_dir) = exe.parent().map(Path::to_path_buf) else {
            self.status_message = "Invalid generals.exe path".to_string();
            return;
        };

        let selected_version = self.selected_version_path().map(PathBuf::from);
        if self.selected_mod.is_some() && selected_version.is_none() {
            self.status_message = "Select a mod version first".to_string();
            return;
        }

        if let Err(err) = splash::prepare_launch(&working_dir, selected_version.as_deref()) {
            self.status_message = format!("Splash preparation failed: {err}");
            return;
        }

        let mut command = Command::new(&exe);
        command.current_dir(&working_dir);
        command.arg("-rk7");
        match self.config.window_mode {
            WindowMode::Fullscreen => {
                command.arg("-fullscreen");
            }
            WindowMode::Windowed => {
                command.arg("-win");
            }
            WindowMode::Borderless => {
                command.arg("-borderless");
            }
        }
        if self.config.quick_start {
            command.arg("-quickstart");
        }

        if let (Some(version_path), Some(mod_entry)) = (selected_version, self.current_mod()) {
            command.arg("-mod").arg(version_path);
            for patch in self.selected_variants(&mod_entry.patches, &self.selected_patches) {
                command.arg("-modpatch").arg(&patch.path);
            }
            for addon in self.selected_variants(&mod_entry.addons, &self.selected_addons) {
                command.arg("-modpatch").arg(&addon.path);
            }
        }

        match command.spawn() {
            Ok(child) => {
                self.save_current_selection();
                let mut status = match self.config.save() {
                    Ok(()) => "Game process started".to_string(),
                    Err(err) => format!("Game started, config save failed: {err}"),
                };

                let (tx, rx) = mpsc::channel();
                thread::spawn(move || {
                    let mut child: Child = child;
                    let _ = child.wait();
                    let _ = tx.send(());
                    // egui often stops pumping while Visible(false); Win32 show
                    // wakes the window even if update() has not run yet.
                    crate::single_instance::show_and_focus();
                });

                let tray = match LauncherTray::create() {
                    Ok(tray) => {
                        ctx.send_viewport_cmd(egui::ViewportCommand::Visible(false));
                        Some(tray)
                    }
                    Err(err) => {
                        status = format!("{status}; tray unavailable: {err}");
                        None
                    }
                };

                self.running_game = Some(RunningGame { rx, tray });
                self.status_message = status;
                ctx.request_repaint_after(Duration::from_millis(250));
            }
            Err(err) => {
                self.status_message = format!("Launch failed: {err}");
            }
        }
    }

    fn restore_launcher_window(ctx: &egui::Context) {
        ctx.send_viewport_cmd(egui::ViewportCommand::Visible(true));
        ctx.send_viewport_cmd(egui::ViewportCommand::Focus);
        crate::single_instance::show_and_focus();
    }

    fn poll_running_game(&mut self, ctx: &egui::Context) {
        if self.running_game.is_none() {
            return;
        }

        let tray_action = self
            .running_game
            .as_ref()
            .and_then(|g| g.tray.as_ref())
            .and_then(|tray| tray.poll_action());

        match tray_action {
            Some(TrayAction::Show) => {
                Self::restore_launcher_window(ctx);
            }
            Some(TrayAction::Quit) => {
                self.running_game = None;
                ctx.send_viewport_cmd(egui::ViewportCommand::Close);
                return;
            }
            None => {}
        }

        let exit = self
            .running_game
            .as_ref()
            .map(|g| g.rx.try_recv())
            .unwrap_or(Err(TryRecvError::Empty));

        match exit {
            Ok(()) | Err(TryRecvError::Disconnected) => {
                self.running_game = None;
                Self::restore_launcher_window(ctx);
                self.status_message = "Game exited".to_string();
            }
            Err(TryRecvError::Empty) => {
                ctx.request_repaint_after(Duration::from_millis(250));
            }
        }
    }

    fn hotkey_scheme(&self) -> HotkeyScheme {
        let layout = self.options_draft.get_i32("HudLayout").unwrap_or(0);
        HotkeyScheme::from_hud_layout(layout)
    }

    fn hotkeys_file_path(&self) -> PathBuf {
        hotkeys_ini_path_for(self.hotkey_scheme().file_name())
    }

    fn hotkey_mod_overlays(&self) -> Vec<PathBuf> {
        let mut overlays = Vec::new();
        let Some(mod_entry) = self.current_mod() else {
            return overlays;
        };
        if let Some(version) = self.selected_version_path() {
            overlays.push(version.to_path_buf());
        }
        for patch in self.selected_variants(&mod_entry.patches, &self.selected_patches) {
            overlays.push(patch.path.clone());
        }
        for addon in self.selected_variants(&mod_entry.addons, &self.selected_addons) {
            overlays.push(addon.path.clone());
        }
        overlays
    }

    fn reload_hotkey_catalog(&mut self) {
        let exe = PathBuf::from(&self.config.generals_exe);
        let overlays = self.hotkey_mod_overlays();
        let text_language = self.options_draft.get_i32("TextLanguage").unwrap_or(0);
        self.hotkey_catalog = CommandCatalog::load_with(&exe, text_language);
        self.hotkey_catalog.apply_scheme(self.hotkey_scheme());
        self.hotkey_bar_catalog = CommandBarCatalog::load_with(&exe, &overlays, text_language);
        self.hotkey_cameos.clear();
        self.hotkey_faction = 0;
        self.hotkey_object = 0;
        if !self.hotkey_catalog.loaded_command_map && !self.hotkey_catalog.note.is_empty() {
            if self.status_message.is_empty() {
                self.status_message = self.hotkey_catalog.note.clone();
            }
        } else if !self.hotkey_bar_catalog.note.is_empty() && self.status_message.is_empty() {
            self.status_message = self.hotkey_bar_catalog.note.clone();
        }
    }

    /// Reload only the scheme's Hotkeys*.ini (keeps Options.ini draft). Used when HudLayout flips.
    fn reload_hotkeys_for_scheme(&mut self) {
        let rows = self.hotkey_catalog.format_rows();
        let hotkeys_path = self.hotkeys_file_path();
        match HotkeysIni::load_from(&hotkeys_path, &rows) {
            Ok(ini) => {
                self.hotkeys_saved = ini.clone();
                self.hotkeys_draft = ini;
            }
            Err(err) => {
                self.status_message = format!("{} load failed: {err}", hotkeys_path.display());
                self.hotkeys_saved = HotkeysIni::default();
                self.hotkeys_draft = HotkeysIni::default();
            }
        }
        self.hotkey_capture = HotkeyCapture::None;
        self.hotkey_conflict = None;
        self.refresh_hotkey_note();
    }

    fn reload_settings_files(&mut self) {
        let prior_language = self.options_draft.get_i32("TextLanguage").unwrap_or(0);
        match OptionsIni::load_from(options_ini_path()) {
            Ok(mut ini) => {
                // Keys the game omits still use engine defaults in-game; fill those so the
                // launcher UI matches what the player already sees, without overwriting saved lines.
                self.options_file_keys = ini.keys_lowercase().cloned().collect();
                for (key, value) in SETTINGS_DEFAULTS {
                    if graphics_quality::is_classic_custom_only_key(key) {
                        continue;
                    }
                    if ini.get_string(key).is_none() {
                        ini.set_string(key, *value);
                    }
                }
                graphics_quality::expand_for_display(&mut ini);
                self.options_saved = ini.clone();
                self.options_draft = ini;
            }
            Err(err) => {
                self.status_message = format!("Options.ini load failed: {err}");
                self.options_saved = OptionsIni::default();
                self.options_draft = OptionsIni::default();
                self.options_file_keys.clear();
            }
        }

        let rows = self.hotkey_catalog.format_rows();
        let hotkeys_path = self.hotkeys_file_path();
        match HotkeysIni::load_from(&hotkeys_path, &rows) {
            Ok(ini) => {
                self.hotkeys_saved = ini.clone();
                self.hotkeys_draft = ini;
            }
            Err(err) => {
                self.status_message = format!("{} load failed: {err}", hotkeys_path.display());
                self.hotkeys_saved = HotkeysIni::default();
                self.hotkeys_draft = HotkeysIni::default();
            }
        }

        // Home window-mode button follows Options.ini from the last game session.
        let before = self.config.window_mode;
        self.sync_window_mode_from_options();
        if self.config.window_mode != before {
            let _ = self.config.save();
        }

        self.selected_hotkey_command = self
            .hotkey_catalog
            .list_rows()
            .next()
            .map(|(_, r)| r.id.clone());
        self.selected_hotkey_button = None;
        self.selected_hotkey_button_slot = None;
        self.hotkey_faction = 0;
        self.hotkey_object = 0;
        self.hotkey_capture = HotkeyCapture::None;
        self.hotkey_active = HotkeyActive::Commands;
        self.hotkey_hold_candidate.clear();
        self.refresh_hotkey_note();
        let new_lang = self.options_draft.get_i32("TextLanguage").unwrap_or(0);
        if new_lang != prior_language {
            self.reload_hotkey_catalog();
        }
    }

    fn reset_options_defaults(&mut self) {
        for (key, value) in SETTINGS_DEFAULTS {
            if graphics_quality::is_classic_custom_only_key(key) {
                continue;
            }
            self.options_draft.set_string(key, *value);
        }
        graphics_quality::apply_high_preset_defaults(&mut self.options_draft);
        self.hotkeys_draft = HotkeysIni::default();
        self.hotkey_capture = HotkeyCapture::None;
        self.refresh_hotkey_note();
    }

    fn accept_options_changes(&mut self) {
        let options_path = options_ini_path();
        let hotkeys_path = self.hotkeys_file_path();
        let mut to_save = self.options_draft.clone();
        graphics_quality::clean_ini_for_save(&mut to_save);
        if let Err(err) = to_save.save_to(&options_path) {
            self.status_message = format!("Options.ini save failed: {err}");
            return;
        }
        let rows = self.hotkey_catalog.format_rows();
        if let Err(err) = self.hotkeys_draft.save_to(&hotkeys_path, &rows) {
            self.status_message = format!("Hotkeys.ini save failed: {err}");
            return;
        }

        self.options_draft = to_save.clone();
        self.options_saved = to_save;
        self.hotkeys_saved = self.hotkeys_draft.clone();
        self.sync_window_mode_from_options();
        let _ = self.config.save();
        self.status_message = format!(
            "Saved {} and {}",
            options_path.display(),
            hotkeys_path.display()
        );
        self.reload_settings_files();
    }

    fn cancel_options_changes(&mut self) {
        self.reload_settings_files();
    }

    fn sync_window_mode_from_options(&mut self) {
        let mode = self.options_draft.get_i32("WindowMode").unwrap_or(0);
        self.config.window_mode = match mode {
            1 => WindowMode::Windowed,
            2 => WindowMode::Borderless,
            _ => WindowMode::Fullscreen,
        };
    }

    fn toggle_selected_mod(&mut self, mod_name: &str) {
        if self.selected_mod.as_deref() == Some(mod_name) {
            self.selected_mod = None;
            self.selected_version = None;
            self.selected_patches.clear();
            self.selected_addons.clear();
            self.hero_fingerprint = None;
            self.hero_source = None;
            self.variant_catalog = None;
            if self.mod_tab != ModTab::Mods {
                self.mod_tab = ModTab::Mods;
            }
            self.reload_hotkey_catalog();
            return;
        }
        self.save_current_selection();
        self.selected_mod = Some(mod_name.to_string());
        self.load_selection_for_current_mod();
        self.hero_fingerprint = None;
        self.hero_source = None;
        if matches!(self.mod_tab, ModTab::Patches | ModTab::Addons) {
            self.variant_catalog = None;
        }
        self.reload_hotkey_catalog();
    }

    fn add_mod_from_local(&mut self) {
        if let Some(source) = FileDialog::new()
            .set_title("Select mod folder (Cancel to pick a .zip)")
            .pick_folder()
        {
            self.import_mod_path(source);
            return;
        }
        let Some(source) = FileDialog::new()
            .add_filter("Archives", &["zip"])
            .set_title("Select mod archive")
            .pick_file()
        else {
            return;
        };
        self.import_mod_path(source);
    }

    fn import_mod_path(&mut self, source: PathBuf) {
        let mods_root = PathBuf::from(&self.config.glm_library);
        match import_mod_auto(&source, mods_root) {
            Ok(path) => {
                self.status_message = format!("Imported mod from {}", path.display());
                self.refresh_scan();
            }
            Err(err) => self.status_message = format!("Import failed: {err}"),
        }
    }

    fn add_variant_from_local(&mut self, kind: &str) {
        let Some(mod_name) = self.selected_mod.clone() else {
            return;
        };
        if let Some(source) = FileDialog::new()
            .set_title(format!("Select {kind} folder (Cancel to pick a .zip)"))
            .pick_folder()
        {
            self.import_variant_auto(kind, &mod_name, source);
            return;
        }
        let Some(source) = FileDialog::new()
            .add_filter("Archives", &["zip"])
            .set_title(format!("Select {kind} archive"))
            .pick_file()
        else {
            return;
        };
        self.import_variant_auto(kind, &mod_name, source);
    }

    fn import_variant_auto(&mut self, kind: &str, mod_name: &str, source: PathBuf) {
        let stem = source
            .file_stem()
            .or_else(|| source.file_name())
            .map(|s| s.to_string_lossy().to_string())
            .unwrap_or_else(|| "Imported".to_string());
        let mods_root = PathBuf::from(&self.config.glm_library);
        match import_variant(&source, mods_root, mod_name, kind, &stem, "Imported") {
            Ok(path) => {
                self.status_message = format!("Imported {kind} into {}", path.display());
                self.refresh_scan();
            }
            Err(err) => self.status_message = format!("Import failed: {err}"),
        }
    }

    fn show_home_page(&mut self, ui: &mut egui::Ui) {
        let theme = self.launcher_theme.clone();
        let full = ui.max_rect();
        let painter = ui.painter().with_clip_rect(full);

        if let Some(hero) = &self.hero_texture {
            theme::paint_hero_cover(&painter, hero, full);
        } else {
            painter.rect_filled(full, 0.0, theme.panel_fill);
            painter.text(
                full.center(),
                egui::Align2::CENTER_CENTER,
                "Install_Final.bmp",
                egui::FontId::proportional(18.0),
                ui.visuals().weak_text_color(),
            );
        }
        theme::paint_vignette(&painter, full);

        let layout = theme::home_layout(full);
        let meta_font = egui::FontId::proportional(14.0 * layout.scale.clamp(0.85, 1.4));
        painter.text(
            egui::pos2(layout.meta_left.left(), layout.meta_left.bottom()),
            egui::Align2::LEFT_BOTTOM,
            self.game_meta_label(),
            meta_font.clone(),
            theme.glow,
        );
        if let Some(mod_label) = self.mod_meta_label() {
            painter.text(
                egui::pos2(layout.meta_right.right(), layout.meta_right.bottom()),
                egui::Align2::RIGHT_BOTTOM,
                mod_label,
                meta_font,
                theme.glow,
            );
        }

        let mode_label = Self::window_mode_label(self.config.window_mode);
        let patched = self.game_patched;

        if patched {
            theme::home_slot_ui(ui, layout.side_left, |ui| {
                if ui
                    .add(theme::accent_home_fixed_button(
                        mode_label,
                        &theme,
                        false,
                        layout.side_w,
                        layout.side_h,
                    ))
                    .clicked()
                {
                    self.config.window_mode = Self::cycle_window_mode(self.config.window_mode);
                    let mode_value = match self.config.window_mode {
                        WindowMode::Fullscreen => 0,
                        WindowMode::Windowed => 1,
                        WindowMode::Borderless => 2,
                    };
                    self.options_draft.set_i32("WindowMode", mode_value);
                    self.options_saved.set_i32("WindowMode", mode_value);
                    let _ = self.options_draft.save_to(options_ini_path());
                    let _ = self.config.save();
                }
            });
        }

        let patch_busy = self.pending_patch.is_some();
        let game_running = self.running_game.is_some();
        theme::home_slot_ui(ui, layout.launch, |ui| {
            let label = if patched { "Launch" } else { "Patch" };
            let response = ui.add_enabled(
                (!patch_busy || patched) && !(patched && game_running),
                theme::accent_home_fixed_button(
                    label,
                    &theme,
                    true,
                    layout.launch_w,
                    layout.launch_h,
                ),
            );
            if response.clicked() {
                if patched {
                    self.launch_game(ui.ctx());
                } else {
                    self.patch_game();
                }
            }
        });

        if patched {
            theme::home_slot_ui(ui, layout.side_right, |ui| {
                let quick_label = theme::checked_label("Quick start", self.config.quick_start);
                if ui
                    .add(theme::accent_home_fixed_button(
                        &quick_label,
                        &theme,
                        false,
                        layout.side_w,
                        layout.side_h,
                    ))
                    .clicked()
                {
                    self.config.quick_start = !self.config.quick_start;
                    let _ = self.config.save();
                }
            });
        }

        let row2_labels = ["Settings", "Mods", "Game Path", "About"];
        for (slot, label) in row2_labels.iter().enumerate() {
            theme::home_slot_ui(ui, layout.row2[slot], |ui| {
                if ui
                    .add(theme::accent_home_fixed_button(
                        label,
                        &theme,
                        false,
                        layout.row2_w,
                        layout.row2_h,
                    ))
                    .clicked()
                {
                    match *label {
                        "Settings" => self.page = Page::GameSettings,
                        "Mods" => self.page = Page::ModSelector,
                        "Game Path" => self.open_game_path_picker(),
                        "About" => self.show_about = true,
                        _ => {}
                    }
                }
            });
        }
    }

    fn show_about_dialog(&mut self, ctx: &egui::Context) {
        if !self.show_about {
            return;
        }

        egui::Window::new("Generals 64bit")
            .collapsible(false)
            .resizable(false)
            .anchor(egui::Align2::CENTER_CENTER, [0.0, 0.0])
            .show(ctx, |ui| {
                ui.label("Command & Conquer Generals: Zero Hour Reforged game launcher.");
                if ui.button("Close").clicked() {
                    self.show_about = false;
                }
            });
    }

    fn enforce_viewport_aspect(ctx: &egui::Context) {
        // Tight lock to Install_Final.bmp 4:3.
        const EPS: f32 = 0.004;

        let Some((w, h)) = ctx.input(|i| {
            i.viewport()
                .inner_rect
                .map(|r| (r.width(), r.height()))
        }) else {
            return;
        };

        if w <= 1.0 || h <= 1.0 {
            return;
        }

        let aspect = w / h;
        if (aspect - theme::VIEWPORT_ASPECT).abs() <= EPS {
            return;
        }

        // Prefer keeping width; derive height from 4:3, then enforce mins.
        let mut new_w = w.max(theme::MIN_INNER_WIDTH);
        let mut new_h = new_w / theme::VIEWPORT_ASPECT;
        if new_h < theme::MIN_INNER_HEIGHT {
            new_h = theme::MIN_INNER_HEIGHT;
            new_w = new_h * theme::VIEWPORT_ASPECT;
        }

        if (new_w - w).abs() > 0.5 || (new_h - h).abs() > 0.5 {
            ctx.send_viewport_cmd(egui::ViewportCommand::InnerSize(egui::vec2(new_w, new_h)));
        }
    }

    const SETTINGS_GROUP_SPACING: f32 = 8.0;

    fn settings_body_width() -> f32 {
        SETTINGS_BODY_W.with(|c| c.get()).max(1.0)
    }

    /// Exactly two equal-width columns. Total width = `SETTINGS_BODY_W` (viewport body).
    /// Row items share the taller height; the shorter frame is extended to match.
    ///
    /// Uses `new_child` + `allocate_exact_size` so a wide Frame/combo cannot expand the
    /// parent ScrollArea past VW (egui `scope_builder` advances by child `min_rect` width).
    fn settings_row(ui: &mut egui::Ui, mut add: impl FnMut(usize, &mut egui::Ui)) {
        let row_w = Self::settings_body_width();
        let gap = Self::SETTINGS_GROUP_SPACING;
        let col_w = ((row_w - gap) * 0.5).floor().max(1.0);
        let col1_w = (row_w - gap - col_w).max(1.0);
        let top_left = ui.cursor().min;
        // ScrollArea gives content a viewport-tall max_rect. Using available_height() here
        // capped each group to the visible area, so tall tabs could not scroll to their end.
        const SLOT_H: f32 = 10_000.0;
        let accent = ui.visuals().widgets.inactive.bg_stroke.color;
        let fill = egui::Color32::from_rgb(12, 14, 18);

        let mut heights = [0.0_f32; 2];
        let mut origins = [None; 2];
        let mut widths = [0.0_f32; 2];

        for i in 0..2 {
            let this_w = if i == 0 { col_w } else { col1_w };
            let x = top_left.x + (i as f32) * (col_w + gap);
            let slot =
                egui::Rect::from_min_size(egui::pos2(x, top_left.y), egui::vec2(this_w, SLOT_H));
            if slot.width() < 1.0 {
                continue;
            }
            {
                let mut col = ui.new_child(
                    egui::UiBuilder::new()
                        .max_rect(slot)
                        .layout(egui::Layout::top_down(egui::Align::Min)),
                );
                // Clip X to the column; do not clip Y to the viewport (need full height).
                let mut col_clip = ui.clip_rect();
                col_clip.min.x = slot.min.x;
                col_clip.max.x = slot.max.x;
                col.set_clip_rect(col_clip);
                col.set_max_width(this_w);
                col.set_width(this_w);
                col.set_min_width(this_w);
                add(i, &mut col);
                let h = col.min_rect().height();
                if h > 1.0 {
                    heights[i] = h;
                    origins[i] = Some(egui::pos2(x, top_left.y));
                    widths[i] = this_w;
                }
            }
        }

        let row_h = heights[0].max(heights[1]).max(1.0);

        // Stretch shorter item to the taller height (same row).
        for i in 0..2 {
            let Some(origin) = origins[i] else {
                continue;
            };
            if row_h - heights[i] <= 0.5 {
                continue;
            }
            let full = egui::Rect::from_min_size(origin, egui::vec2(widths[i], row_h));
            let below = egui::Rect::from_min_max(
                egui::pos2(full.left(), origin.y + heights[i] - 1.0),
                full.max,
            );
            let painter = ui.painter().with_clip_rect(ui.clip_rect());
            painter.rect_filled(below, 0.0, fill);
            painter.rect_stroke(
                full,
                0.0,
                egui::Stroke::new(1.0_f32, accent),
                egui::StrokeKind::Inside,
            );
        }

        ui.allocate_exact_size(egui::vec2(row_w, row_h), egui::Sense::hover());
        ui.add_space(gap);
    }

    fn show_settings_group(
        ui: &mut egui::Ui,
        theme: &LauncherTheme,
        title: &str,
        add: impl FnOnce(&mut egui::Ui),
    ) {
        // Always fill the column width (50% of the settings body row).
        let w = ui.max_rect().width().min(ui.available_width()).max(1.0);
        ui.set_width(w);
        ui.set_min_width(w);
        ui.set_max_width(w);
        theme::accent_group_frame(theme).show(ui, |ui| {
            ui.set_width(ui.available_width());
            ui.set_min_width(ui.available_width());
            ui.set_max_width(ui.available_width());
            ui.vertical(|ui| {
                ui.set_width(ui.available_width());
                ui.set_max_width(ui.available_width());
                ui.label(RichText::new(title).strong().color(egui::Color32::WHITE));
                ui.add_space(4.0);
                add(ui);
            });
        });
    }

    fn banner_texture_from_path(
        &mut self,
        ctx: &egui::Context,
        key: &str,
        splash_path: &Path,
    ) -> Option<TextureHandle> {
        if let Some(tex) = self.banner_textures.get(key) {
            return Some(tex.clone());
        }
        if !splash_path.is_file() {
            return None;
        }
        match splash::load_hero_splash(splash_path) {
            Ok(image) => {
                let color = dynamic_image_to_color_image(image);
                Some(insert_banner_textures(ctx, &mut self.banner_textures, key, color))
            }
            Err(_) => None,
        }
    }

    fn banner_texture_from_url(
        &mut self,
        ctx: &egui::Context,
        key: &str,
        url: &str,
    ) -> Option<TextureHandle> {
        banner_texture_from_url_cache(
            ctx,
            &mut self.banner_textures,
            &mut self.banner_failed,
            key,
            url,
        )
    }

    fn banner_gray_texture(&self, key: &str) -> Option<TextureHandle> {
        self.banner_textures.get(&format!("{key}::gray")).cloned()
    }

    fn pending_mod_download(&self, mod_name: &str) -> bool {
        self.pending_install.as_ref().is_some_and(|p| {
            matches!(p.kind, CatalogKind::Mods) && catalog::names_equal(&p.entry_name, mod_name)
        })
    }

    fn pending_variant_download(&self, kind: CatalogKind, entry_name: &str) -> bool {
        self.pending_install.as_ref().is_some_and(|p| {
            p.kind == kind && catalog::names_equal(&p.entry_name, entry_name)
        })
    }

    fn cancel_pending_install(&mut self) {
        if let Some(pending) = self.pending_install.as_ref() {
            pending.cancel.store(true, Ordering::Relaxed);
            self.status_message = "Canceling…".to_string();
        }
    }

    fn show_mod_selector_page(&mut self, ui: &mut egui::Ui) {
        let theme = self.launcher_theme.clone();
        let variants_enabled = self.selected_mod.is_some();
        let add_from_files_enabled = self.mod_tab == ModTab::Mods || variants_enabled;
        let mod_tab = self.mod_tab;

        ui.horizontal(|ui| {
            if ui
                .add(theme::accent_button_compact("< Back", &theme, 90.0))
                .clicked()
            {
                self.page = Page::Home;
            }
            ui.add_space(8.0);
            ui.heading(RichText::new("Mods").color(egui::Color32::WHITE));
        });
        ui.add_space(6.0);

        let selected_name = self
            .selected_mod
            .clone()
            .unwrap_or_else(|| "...".to_string());
        let patches_label = format!("Patches for {selected_name}");
        let addons_label = format!("Addons for {selected_name}");

        ui.horizontal(|ui| {
            if theme::accent_tab(ui, self.mod_tab == ModTab::Mods, "Mods", &theme).clicked() {
                self.mod_tab = ModTab::Mods;
            }
            ui.add_enabled_ui(variants_enabled, |ui| {
                if theme::accent_tab(ui, self.mod_tab == ModTab::Patches, &patches_label, &theme)
                    .clicked()
                {
                    self.mod_tab = ModTab::Patches;
                }
            });
            ui.add_enabled_ui(variants_enabled, |ui| {
                if theme::accent_tab(ui, self.mod_tab == ModTab::Addons, &addons_label, &theme)
                    .clicked()
                {
                    self.mod_tab = ModTab::Addons;
                }
            });
            ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                ui.add_enabled_ui(add_from_files_enabled, |ui| {
                    if mod_tab == ModTab::Mods {
                        ui.add_enabled_ui(self.pending_install.is_none(), |ui| {
                            if ui
                                .add(theme::accent_button_compact("ADD MOD!", &theme, 120.0))
                                .clicked()
                            {
                                self.open_catalog_dialog(CatalogKind::Mods);
                            }
                        });
                        ui.add_space(theme::BUTTON_ROW_GAP);
                    }
                    if ui
                        .add(theme::accent_button_compact("Add from files", &theme, 130.0))
                        .clicked()
                    {
                        match mod_tab {
                            ModTab::Mods => self.add_mod_from_local(),
                            ModTab::Patches => self.add_variant_from_local("Patches"),
                            ModTab::Addons => self.add_variant_from_local("Addons"),
                        }
                    }
                });
            });
        });
        ui.add_space(8.0);
        if let Some(pending) = self.pending_install.as_ref() {
            ui.label(
                RichText::new(pending.status.clone())
                    .color(theme.glow)
                    .size(12.0),
            );
            ui.add_space(4.0);
        }

        // --- BODY: Settings-style constrained scroll (no footer — ADD actions in header) ---
        let body_rect = ui.available_rect_before_wrap().intersect(ui.clip_rect());
        let body_h = body_rect.height().max(0.0);
        let content_w = body_rect.width().floor().max(1.0);

        ui.scope_builder(egui::UiBuilder::new().max_rect(body_rect), |ui| {
            ui.set_clip_rect(body_rect.intersect(ui.clip_rect()));
            ui.set_height(body_h);
            ui.set_max_width(content_w);
            egui::ScrollArea::vertical()
                .id_salt("mod-selector-body-scroll")
                .auto_shrink([false, false])
                .max_height(body_h)
                .max_width(content_w)
                .show(ui, |ui| {
                    ui.set_clip_rect(ui.clip_rect().intersect(body_rect));
                    ui.set_max_width(content_w);
                    match self.mod_tab {
                        ModTab::Mods => self.show_mod_cards(ui),
                        ModTab::Patches => self.show_variant_tab(ui, true),
                        ModTab::Addons => self.show_variant_tab(ui, false),
                    }
                });
        });
    }

    fn show_mod_cards(&mut self, ui: &mut egui::Ui) {
        let theme = self.launcher_theme.clone();
        let game_dir = self.current_game_dir();

        let mut cancel_pending = false;
        let pending_ghost = self.pending_install.as_ref().and_then(|p| {
            if !matches!(p.kind, CatalogKind::Mods) {
                return None;
            }
            let already = self
                .mods
                .iter()
                .any(|m| catalog::names_equal(&m.name, &p.entry_name));
            if already {
                None
            } else {
                Some((
                    p.entry_name.clone(),
                    p.version.clone(),
                    p.banner_url.clone(),
                    p.status.clone(),
                    p.progress_fraction,
                ))
            }
        });
        if let Some((name, version, banner_url, status, progress_fraction)) = pending_ghost {
            theme::accent_group_frame_selected(&theme, true).show(ui, |ui| {
                ui.set_min_width(ui.available_width());
                ui.horizontal(|ui| {
                    ui.vertical(|ui| {
                        ui.label(
                            RichText::new(&name)
                                .strong()
                                .color(theme.glow)
                                .size(14.0),
                        );
                        ui.label(
                            RichText::new(format!("Downloading: {version}"))
                                .color(egui::Color32::from_rgb(160, 168, 180))
                                .size(12.0),
                        );
                    });
                    ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                        if ui
                            .add(theme::accent_button_compact("Cancel", &theme, 80.0))
                            .clicked()
                        {
                            cancel_pending = true;
                        }
                    });
                });
                ui.add_space(6.0);
                let banner_tex = banner_url.as_deref().and_then(|url| {
                    let key = format!("pending::{name}::ui-image::{url}");
                    self.banner_texture_from_url(ui.ctx(), &key, url)
                        .map(|tex| (key, tex))
                });
                let banner_w = ui.available_width();
                let banner_height = banner_tex
                    .as_ref()
                    .map(|(_, tex)| {
                        let size = tex.size_vec2();
                        if size.y > 0.0 {
                            theme::banner_height_for_aspect(banner_w, size.x / size.y)
                        } else {
                            theme::banner_height_fallback(banner_w)
                        }
                    })
                    .unwrap_or_else(|| theme::banner_height_fallback(banner_w));
                let (rect, _) = ui.allocate_exact_size(
                    egui::vec2(banner_w, banner_height),
                    egui::Sense::hover(),
                );
                ui.painter()
                    .rect_filled(rect, 0.0, egui::Color32::from_rgb(6, 8, 12));
                ui.painter().rect_stroke(
                    rect,
                    0.0,
                    egui::Stroke::new(2.0_f32, theme.glow),
                    egui::StrokeKind::Inside,
                );
                let shown = progress_fraction_shown(ui, progress_fraction);
                if let Some((key, color_tex)) = banner_tex.as_ref() {
                    if let Some(gray_tex) = self.banner_gray_texture(key) {
                        theme::paint_banner_download_progress(
                            ui.painter(),
                            color_tex,
                            &gray_tex,
                            rect.shrink(1.0),
                            shown,
                        );
                    } else {
                        theme::paint_hero_cover(ui.painter(), color_tex, rect.shrink(1.0));
                    }
                } else {
                    let mut clip = rect.shrink(1.0);
                    clip.max.x = clip.min.x + clip.width() * shown;
                    ui.painter().rect_filled(
                        clip,
                        0.0,
                        egui::Color32::from_rgba_unmultiplied(
                            theme.accent.r(),
                            theme.accent.g(),
                            theme.accent.b(),
                            120,
                        ),
                    );
                }
                ui.add_space(4.0);
                ui.label(
                    RichText::new(status)
                        .color(egui::Color32::from_rgb(160, 168, 180))
                        .size(11.0),
                );
            });
            ui.add_space(8.0);
            ui.ctx().request_repaint();
        }

        for mod_entry in self.mods.clone() {
            let selected = self
                .selected_mod
                .as_ref()
                .map(|name| name == &mod_entry.name)
                .unwrap_or(false);
            let latest = mod_entry
                .versions
                .first()
                .map(|v| v.name.clone())
                .unwrap_or_else(|| "No versions".to_string());
            let mut local_version = if selected {
                self.selected_version.clone().unwrap_or(latest.clone())
            } else {
                latest.clone()
            };
            let version_path = mod_entry
                .versions
                .iter()
                .find(|v| v.name == local_version)
                .or_else(|| mod_entry.versions.first())
                .map(|v| v.path.clone());

            let mut want_toggle = false;
            theme::accent_group_frame_selected(&theme, selected).show(ui, |ui| {
                ui.set_min_width(ui.available_width());
                let title_color = if selected {
                    theme.glow
                } else {
                    egui::Color32::WHITE
                };

                // Header: left title block + banner are the select hit targets.
                // Version/Delete stay outside that sense so combo clicks do not deselect.
                // Plain labels (not selectable_label) avoid egui's gray selection pill.
                ui.horizontal_top(|ui| {
                    let controls_w = 280.0_f32;
                    let select_w = (ui.available_width() - controls_w).max(120.0);
                    let (select_rect, select_resp) = ui.allocate_exact_size(
                        egui::vec2(select_w, 48.0),
                        egui::Sense::click(),
                    );
                    ui.scope_builder(egui::UiBuilder::new().max_rect(select_rect), |ui| {
                        ui.vertical(|ui| {
                            ui.label(
                                RichText::new(&mod_entry.name)
                                    .strong()
                                    .color(title_color)
                                    .size(14.0),
                            );
                            ui.label(
                                RichText::new(format!("Latest Version: {latest}"))
                                    .color(egui::Color32::from_rgb(160, 168, 180))
                                    .size(12.0),
                            );
                        });
                    });
                    if select_resp.clicked() {
                        want_toggle = true;
                    }

                    ui.with_layout(egui::Layout::right_to_left(egui::Align::TOP), |ui| {
                        theme::version_chrome_frame(&theme).show(ui, |ui| {
                            ui.horizontal(|ui| {
                                ui.set_min_width(260.0);
                                egui::ComboBox::from_id_salt(format!(
                                    "version-chrome-{}",
                                    mod_entry.name
                                ))
                                .selected_text(local_version.clone())
                                .width(170.0)
                                .show_ui(ui, |ui| {
                                    for version in &mod_entry.versions {
                                        ui.selectable_value(
                                            &mut local_version,
                                            version.name.clone(),
                                            version.name.clone(),
                                        );
                                    }
                                });
                                if ui
                                    .add(theme::accent_button_compact("Delete", &theme, 70.0))
                                    .clicked()
                                {
                                    self.delete_target = Some(DeleteTarget::Mod {
                                        name: mod_entry.name.clone(),
                                        path: mod_entry.path.clone(),
                                    });
                                }
                                let (chevron_rect, _) = ui.allocate_exact_size(
                                    egui::vec2(14.0, 18.0),
                                    egui::Sense::hover(),
                                );
                                theme::paint_chevron_down(
                                    ui.painter(),
                                    chevron_rect.center(),
                                    theme.accent,
                                );
                            });
                        });
                    });
                });

                if selected && self.selected_version.as_deref() != Some(local_version.as_str()) {
                    self.selected_version = Some(local_version.clone());
                    self.hero_source = None;
                    self.hero_fingerprint = None;
                    self.reload_hotkey_catalog();
                }

                ui.add_space(6.0);
                // Card art = GenLauncher banner (UIImageSourceLink). Install_Final is splash only.
                let manifest = self.resolve_mod_manifest(
                    version_path.as_deref(),
                    Some(mod_entry.name.as_str()),
                );
                let ui_image_url = manifest
                    .as_ref()
                    .and_then(|m| m.ui_image_url())
                    .map(str::to_string);
                let splash_file = version_path.as_ref().and_then(|path| {
                    let direct = path.join("Install_Final.bmp");
                    if direct.is_file() {
                        Some(direct)
                    } else {
                        game_dir
                            .as_ref()
                            .and_then(|game| splash::resolve_splash(game, Some(path)))
                    }
                });

                let downloading = self.pending_mod_download(&mod_entry.name);
                let pending_frac = self
                    .pending_install
                    .as_ref()
                    .filter(|p| {
                        matches!(p.kind, CatalogKind::Mods)
                            && catalog::names_equal(&p.entry_name, &mod_entry.name)
                    })
                    .map(|p| p.progress_fraction);
                let banner_pair = if let Some(url) = ui_image_url.as_deref() {
                    let key = format!("{}::ui-image::{url}", mod_entry.name);
                    self.banner_texture_from_url(ui.ctx(), &key, url)
                        .map(|tex| (key, tex))
                } else if let Some(splash_file) = splash_file.as_ref() {
                    let key = format!("{}::{}", mod_entry.name, splash_file.display());
                    self.banner_texture_from_path(ui.ctx(), &key, splash_file)
                        .map(|tex| (key, tex))
                } else if downloading {
                    let pending_url = self
                        .pending_install
                        .as_ref()
                        .and_then(|p| p.banner_url.clone());
                    pending_url.and_then(|url| {
                        let key = format!("pending::{}::ui-image::{url}", mod_entry.name);
                        self.banner_texture_from_url(ui.ctx(), &key, &url)
                            .map(|tex| (key, tex))
                    })
                } else {
                    None
                };

                let banner_w = ui.available_width();
                let banner_height = banner_pair
                    .as_ref()
                    .map(|(_, tex)| {
                        let size = tex.size_vec2();
                        if size.y > 0.0 {
                            theme::banner_height_for_aspect(banner_w, size.x / size.y)
                        } else {
                            theme::banner_height_fallback(banner_w)
                        }
                    })
                    .unwrap_or_else(|| theme::banner_height_fallback(banner_w));
                let (rect, response) = ui.allocate_exact_size(
                    egui::vec2(banner_w, banner_height),
                    egui::Sense::click(),
                );
                let stroke = egui::Stroke::new(
                    if selected || downloading {
                        2.0_f32
                    } else {
                        1.0_f32
                    },
                    if downloading {
                        theme.glow
                    } else if selected {
                        theme.glow
                    } else {
                        theme.accent
                    },
                );
                ui.painter()
                    .rect_filled(rect, 0.0, egui::Color32::from_rgb(6, 8, 12));
                ui.painter()
                    .rect_stroke(rect, 0.0, stroke, egui::StrokeKind::Inside);

                if downloading {
                    let shown = progress_fraction_shown(ui, pending_frac.flatten());
                    if let Some((key, color_tex)) = banner_pair.as_ref() {
                        if let Some(gray_tex) = self.banner_gray_texture(key) {
                            theme::paint_banner_download_progress(
                                ui.painter(),
                                color_tex,
                                &gray_tex,
                                rect.shrink(1.0),
                                shown,
                            );
                        } else {
                            theme::paint_hero_cover(ui.painter(), color_tex, rect.shrink(1.0));
                        }
                    }
                    ui.ctx().request_repaint();
                } else if let Some((_, tex)) = banner_pair.as_ref() {
                    theme::paint_hero_cover(ui.painter(), tex, rect.shrink(1.0));
                } else {
                    ui.painter().text(
                        rect.center(),
                        egui::Align2::CENTER_CENTER,
                        "UIImageSourceLink",
                        egui::FontId::proportional(16.0),
                        egui::Color32::from_rgb(120, 128, 140),
                    );
                }

                if response.clicked() && !downloading {
                    want_toggle = true;
                }
                if downloading {
                    ui.add_space(4.0);
                    ui.horizontal(|ui| {
                        if ui
                            .add(theme::accent_button_compact("Cancel", &theme, 80.0))
                            .clicked()
                        {
                            cancel_pending = true;
                        }
                    });
                }
            });
            if want_toggle {
                self.toggle_selected_mod(&mod_entry.name);
            }
            ui.add_space(8.0);
        }

        if cancel_pending {
            self.cancel_pending_install();
        }
    }

    fn show_installed_variant_row(
        &mut self,
        ui: &mut egui::Ui,
        theme: &LauncherTheme,
        patches: bool,
        variant: &VariantEntry,
        pending_delete: &mut Option<DeleteTarget>,
    ) {
        let id = variant.id();
        theme::accent_group_frame(theme).show(ui, |ui| {
            ui.horizontal(|ui| {
                let mut enabled = if patches {
                    self.selected_patches.contains(&id)
                } else {
                    self.selected_addons.contains(&id)
                };
                let mut selection_changed = false;
                if ui
                    .checkbox(
                        &mut enabled,
                        format!("{} / {}", variant.name, variant.version),
                    )
                    .changed()
                {
                    let selected_set = if patches {
                        &mut self.selected_patches
                    } else {
                        &mut self.selected_addons
                    };
                    if enabled {
                        selected_set.insert(id.clone());
                    } else {
                        selected_set.remove(&id);
                    }
                    selection_changed = true;
                }
                if selection_changed {
                    self.reload_hotkey_catalog();
                }
                if ui
                    .add(theme::accent_button_compact("Delete", theme, 70.0))
                    .clicked()
                {
                    *pending_delete = Some(if patches {
                        DeleteTarget::Patch {
                            label: format!("{} / {}", variant.name, variant.version),
                            path: variant.path.clone(),
                        }
                    } else {
                        DeleteTarget::Addon {
                            label: format!("{} / {}", variant.name, variant.version),
                            path: variant.path.clone(),
                        }
                    });
                }
            });
        });
        ui.add_space(4.0);
    }

    fn show_variant_tab(&mut self, ui: &mut egui::Ui, patches: bool) {
        let theme = self.launcher_theme.clone();
        let ctx = ui.ctx().clone();
        let kind = if patches {
            CatalogKind::Patches
        } else {
            CatalogKind::Addons
        };

        let Some(mod_entry) = self.current_mod().cloned() else {
            ui.label("Select a mod first.");
            self.variant_catalog = None;
            return;
        };

        self.ensure_variant_catalog_fetch(kind);
        self.poll_variant_catalog(&ctx);

        let loading = self
            .variant_catalog
            .as_ref()
            .is_some_and(|v| matches!(v.phase, CatalogPhase::Loading));
        let install_busy = self.pending_install.is_some();
        let busy = loading || install_busy;

        if let Some(state) = self.variant_catalog.as_ref() {
            if matches!(state.phase, CatalogPhase::Loading) {
                ui.label(
                    RichText::new(state.status.clone())
                        .color(theme.glow)
                        .size(12.0),
                );
                ui.add_space(4.0);
                let t = ui.input(|i| i.time) as f32;
                let shown = 0.15 + 0.35 * (t * 2.0).sin().abs();
                paint_catalog_progress(ui, &theme, shown, false);
                ui.add_space(6.0);
            }
        }

        let variants = if patches {
            mod_entry.patches.clone()
        } else {
            mod_entry.addons.clone()
        };

        let catalog_rows: Vec<CatalogRow> = self
            .variant_catalog
            .as_ref()
            .map(|v| v.rows.clone())
            .unwrap_or_default();

        let mut pending_delete = None::<DeleteTarget>;
        let mut install_index: Option<usize> = None;
        let mut cancel_pending = false;

        let local_in_catalog: HashSet<String> = variants
            .iter()
            .filter(|v| {
                catalog_rows
                    .iter()
                    .any(|r| catalog::names_equal(&r.name, &v.name))
            })
            .map(|v| v.id())
            .collect();

        for (row_index, row) in catalog_rows.iter().enumerate() {
            let matching: Vec<&VariantEntry> = variants
                .iter()
                .filter(|v| catalog::names_equal(&v.name, &row.name))
                .collect();
            if !matching.is_empty() {
                for variant in matching {
                    self.show_installed_variant_row(
                        ui,
                        &theme,
                        patches,
                        variant,
                        &mut pending_delete,
                    );
                }
            } else if matches!(
                self.variant_catalog.as_ref().map(|v| v.phase),
                Some(CatalogPhase::Ready)
            ) || self.pending_variant_download(kind, &row.name)
            {
                let version_labels: Vec<String> = row
                    .versions
                    .iter()
                    .map(|v| {
                        let ver = v.manifest.version.trim();
                        if ver.is_empty() {
                            "Imported".to_string()
                        } else {
                            ver.to_string()
                        }
                    })
                    .collect();
                let downloading = self.pending_variant_download(kind, &row.name);
                let pending_frac = self
                    .pending_install
                    .as_ref()
                    .filter(|p| {
                        p.kind == kind && catalog::names_equal(&p.entry_name, &row.name)
                    })
                    .map(|p| p.progress_fraction);
                let selected_version = self
                    .variant_catalog
                    .as_ref()
                    .and_then(|s| s.rows.get(row_index))
                    .map(|r| r.selected_version.clone())
                    .unwrap_or_else(|| row.selected_version.clone());

                let row_w = ui.available_width();
                let (row_rect, _) =
                    ui.allocate_exact_size(egui::vec2(row_w, 40.0), egui::Sense::hover());
                if downloading {
                    let shown = progress_fraction_shown(ui, pending_frac.flatten());
                    theme::paint_row_download_progress(ui.painter(), row_rect, &theme, shown);
                    ui.ctx().request_repaint();
                } else {
                    ui.painter()
                        .rect_filled(row_rect, 0.0, egui::Color32::from_rgb(8, 8, 10));
                    ui.painter().rect_stroke(
                        row_rect,
                        0.0,
                        egui::Stroke::new(1.0_f32, theme.accent),
                        egui::StrokeKind::Inside,
                    );
                }
                ui.scope_builder(egui::UiBuilder::new().max_rect(row_rect), |ui| {
                    ui.horizontal(|ui| {
                        ui.add_space(8.0);
                        ui.label(
                            RichText::new(&row.name)
                                .strong()
                                .color(egui::Color32::WHITE)
                                .size(14.0),
                        );
                        ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                            ui.add_space(6.0);
                            if downloading {
                                if ui
                                    .add(theme::accent_button_compact("Cancel", &theme, 82.0))
                                    .clicked()
                                {
                                    cancel_pending = true;
                                }
                            } else {
                                ui.add_enabled_ui(!busy, |ui| {
                                    if ui
                                        .add(theme::accent_button_compact("Install", &theme, 82.0))
                                        .clicked()
                                    {
                                        install_index = Some(row_index);
                                    }
                                });
                            }
                            theme::version_chrome_frame(&theme).show(ui, |ui| {
                                ui.add_enabled_ui(!busy && !downloading, |ui| {
                                    if let Some(state) = self.variant_catalog.as_mut() {
                                        if let Some(cat_row) = state.rows.get_mut(row_index) {
                                            egui::ComboBox::from_id_salt(format!(
                                                "variant-catalog-ver-{row_index}-{}",
                                                cat_row.name
                                            ))
                                            .selected_text(selected_version.clone())
                                            .width(140.0)
                                            .show_ui(ui, |ui| {
                                                for label in &version_labels {
                                                    ui.selectable_value(
                                                        &mut cat_row.selected_version,
                                                        label.clone(),
                                                        label.clone(),
                                                    );
                                                }
                                            });
                                        }
                                    }
                                });
                            });
                        });
                    });
                });
                ui.add_space(4.0);
            }
        }

        for variant in &variants {
            if !local_in_catalog.contains(&variant.id()) {
                self.show_installed_variant_row(ui, &theme, patches, variant, &mut pending_delete);
            }
        }

        if pending_delete.is_some() {
            self.delete_target = pending_delete;
        }
        if cancel_pending {
            self.cancel_pending_install();
        }
        if let Some(index) = install_index {
            self.start_variant_catalog_install(index);
        }
    }

    fn show_delete_confirm(&mut self, ctx: &egui::Context) {
        let Some(target) = self.delete_target.clone() else {
            return;
        };

        let title = match &target {
            DeleteTarget::Mod { name, .. } => format!("Delete mod \"{name}\"?"),
            DeleteTarget::Patch { label, .. } => format!("Delete patch \"{label}\"?"),
            DeleteTarget::Addon { label, .. } => format!("Delete addon \"{label}\"?"),
        };

        egui::Window::new("Confirm delete")
            .collapsible(false)
            .resizable(false)
            .show(ctx, |ui| {
                ui.label(title);
                ui.horizontal(|ui| {
                    if ui.button("Cancel").clicked() {
                        self.delete_target = None;
                    }
                    if ui.button("Delete").clicked() {
                        let path = match &target {
                            DeleteTarget::Mod { path, .. }
                            | DeleteTarget::Patch { path, .. }
                            | DeleteTarget::Addon { path, .. } => path.clone(),
                        };
                        match fs::remove_dir_all(&path) {
                            Ok(()) => {
                                self.status_message = format!("Deleted {}", path.display());
                                self.delete_target = None;
                                self.refresh_scan();
                            }
                            Err(err) => {
                                self.status_message = format!("Delete failed: {err}");
                            }
                        }
                    }
                });
            });
    }

    fn show_settings_page(&mut self, ui: &mut egui::Ui, ctx: &egui::Context) {
        let theme = self.launcher_theme.clone();

        // --- HEADER ---
        ui.horizontal(|ui| {
            if ui
                .add(theme::accent_button_compact("< Back", &theme, 90.0))
                .clicked()
            {
                self.page = Page::Home;
            }
            ui.add_space(8.0);
            ui.heading(RichText::new("Settings").color(egui::Color32::WHITE));
        });
        ui.add_space(6.0);

        let tabs = [
            (SettingsTab::Display, "Display"),
            (SettingsTab::Graphics, "Graphics"),
            (SettingsTab::Effects, "Effects"),
            (SettingsTab::Water, "Water"),
            (SettingsTab::Audio, "Audio"),
            (SettingsTab::Controls, "Controls"),
            (SettingsTab::Interface, "Interface"),
            (SettingsTab::Network, "Network"),
            (SettingsTab::Hotkeys, "Hotkeys"),
        ];
        ui.horizontal_wrapped(|ui| {
            for (tab, label) in tabs {
                if theme::accent_tab(ui, self.settings_tab == tab, label, &theme).clicked() {
                    self.settings_tab = tab;
                }
            }
        });
        ui.add_space(8.0);

        // --- BODY + FOOTER: pin footer to bottom; width hard-clamped to clip (viewport) ---
        let footer_h = theme::BUTTON_HEIGHT + 16.0;
        let region = ui.available_rect_before_wrap().intersect(ui.clip_rect());
        let footer_rect = egui::Rect::from_min_max(
            egui::pos2(region.left(), region.bottom() - footer_h),
            region.max,
        );
        let body_rect = egui::Rect::from_min_max(
            region.min,
            egui::pos2(region.right(), footer_rect.top() - 4.0),
        );
        let body_h = body_rect.height().max(0.0);
        let full_w = body_rect.width().max(0.0);

        theme::home_slot_ui(ui, footer_rect, |ui| {
            ui.horizontal(|ui| {
                ui.set_height(footer_h);
                let mut defaults =
                    ui.add(theme::settings_footer_button("Defaults", &theme, false));
                if let Some(tip) = options_tooltips::for_control("footer:defaults") {
                    defaults = defaults.on_hover_text(tip);
                }
                if defaults.clicked() {
                    self.reset_options_defaults();
                }
                ui.with_layout(egui::Layout::right_to_left(egui::Align::Center), |ui| {
                    let mut save = ui.add(theme::settings_footer_button("Save", &theme, true));
                    if let Some(tip) = options_tooltips::for_control("footer:save") {
                        save = save.on_hover_text(tip);
                    }
                    if save.clicked() {
                        self.accept_options_changes();
                    }
                    ui.add_space(theme::BUTTON_ROW_GAP);
                    let mut discard =
                        ui.add(theme::settings_footer_button("Discard", &theme, false));
                    if let Some(tip) = options_tooltips::for_control("footer:discard") {
                        discard = discard.on_hover_text(tip);
                    }
                    if discard.clicked() {
                        self.cancel_options_changes();
                    }
                });
            });
        });

        // Body width = page content width (8px margin already on both sides). 50/50 columns
        // must not expand past this — that was clipping Picture's right border past VW.
        let content_w = full_w.floor().max(1.0);
        SETTINGS_BODY_W.with(|c| c.set(content_w));

        ui.scope_builder(egui::UiBuilder::new().max_rect(body_rect), |ui| {
            ui.set_clip_rect(body_rect.intersect(ui.clip_rect()));
            ui.set_height(body_h);
            ui.set_max_width(content_w);
            if self.settings_tab == SettingsTab::Hotkeys {
                ui.set_width(content_w);
                self.show_hotkeys_tab(ui, ctx, body_h);
            } else {
                // Default thin floating scrollbar — do not widen or force-reserve a bar strip.
                egui::ScrollArea::vertical()
                    .id_salt("settings-body-scroll")
                    .auto_shrink([false, false])
                    .max_height(body_h)
                    .max_width(content_w)
                    .show(ui, |ui| {
                        ui.set_clip_rect(ui.clip_rect().intersect(body_rect));
                        ui.set_max_width(content_w);
                        match self.settings_tab {
                            SettingsTab::Display => self.show_display_tab(ui, ctx),
                            SettingsTab::Graphics => self.show_graphics_tab(ui),
                            SettingsTab::Effects => self.show_effects_tab(ui),
                            SettingsTab::Water => self.show_water_tab(ui),
                            SettingsTab::Audio => self.show_audio_tab(ui),
                            SettingsTab::Controls => self.show_controls_tab(ui),
                            SettingsTab::Interface => self.show_interface_tab(ui),
                            SettingsTab::Network => self.show_network_tab(ui),
                            SettingsTab::Hotkeys => {}
                        }
                        // Extra scroll range so the last group clears the body bottom.
                        ui.add_space(12.0);
                    });
            }
        });
    }

    fn show_display_tab(&mut self, ui: &mut egui::Ui, ctx: &egui::Context) {
        let theme = self.launcher_theme.clone();
        // 2 columns only: row1 Screen|Picture, row2 Menus|Models.
        Self::settings_row(ui, |i, ui| match i {
            0 => Self::show_settings_group(ui, &theme, "Screen", |ui| {
                monitor_combo(ui, &theme, ctx, &mut self.options_draft);
                resolution_combo(ui, &theme, &mut self.options_draft);
                enum_combo(
                    ui,
                    &mut self.options_draft,
                    "WindowMode",
                    "Window Mode",
                    WINDOW_MODE_ITEMS,
                );
                enum_combo(
                    ui,
                    &mut self.options_draft,
                    "FullscreenScaling",
                    "Fullscreen Fit",
                    FULLSCREEN_SCALING_ITEMS,
                );
                bool_toggle(ui, &mut self.options_draft, "VSync", "Vertical Sync");
            }),
            1 => Self::show_settings_group(ui, &theme, "Picture", |ui| {
                int_slider(
                    ui,
                    &mut self.options_draft,
                    "Gamma",
                    "Brightness / Gamma",
                    0..=100,
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "StructureCollapse",
                    "Collapsing Buildings",
                );
                bool_toggle(ui, &mut self.options_draft, "SmoothMotion", "Smooth Motion");
                bool_toggle(ui, &mut self.options_draft, "HeatHaze", "Heat Haze");
                bool_toggle(ui, &mut self.options_draft, "GroundFoliage", "Ground Foliage");
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "ShowFPS",
                    "Show FPS Counter",
                );
                enum_combo(
                    ui,
                    &mut self.options_draft,
                    "FrameRateLimit",
                    "Frame Rate Limit",
                    FRAME_RATE_LIMIT_ITEMS,
                );
                enum_combo(
                    ui,
                    &mut self.options_draft,
                    "SunShafts",
                    "Sun Shafts",
                    SUN_SHAFTS_ITEMS,
                );
            }),
            _ => {}
        });
        Self::settings_row(ui, |i, ui| match i {
            0 => Self::show_settings_group(ui, &theme, "Menus", |ui| {
                int_slider(
                    ui,
                    &mut self.options_draft,
                    "MenuTransitionSpeed",
                    "Menu Transition Speed",
                    25..=400,
                );
            }),
            1 => Self::show_settings_group(ui, &theme, "Models", |ui| {
                bool_toggle(ui, &mut self.options_draft, "DetailedModels", "Detailed Models");
                bool_toggle(ui, &mut self.options_draft, "HDTextures", "HD Textures");
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "FullDetailAtDistance",
                    "Full Detail At Distance",
                );
                bool_toggle(ui, &mut self.options_draft, "Ragdoll", "Ragdoll Deaths");
            }),
            _ => {}
        });
    }

    fn show_graphics_tab(&mut self, ui: &mut egui::Ui) {
        let theme = self.launcher_theme.clone();
        Self::settings_row(ui, |i, ui| match i {
            0 => Self::show_settings_group(ui, &theme, "Quality", |ui| {
                detail_preset_combo(
                    ui,
                    &mut self.options_draft,
                    "StaticGameLOD",
                    "Detail Preset",
                    DETAIL_PRESET_ITEMS,
                    ["Ultra", "High", "Medium", "Low", "Custom"].as_ref(),
                );
                graphics_quality_slider(ui, &mut self.options_draft);
                // OptionsMenu shows slider as (2 - TextureReduction); Accept stores the inverse.
                inverted_int_slider(
                    ui,
                    &mut self.options_draft,
                    "TextureReduction",
                    "Texture Resolution",
                    0..=2,
                );
                // UI "Never Lower Detail" is inverted DynamicLOD (checked ⇒ DynamicLOD=no).
                inverted_bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "DynamicLOD",
                    "Never Lower Detail",
                    true,
                );
            }),
            1 => Self::show_settings_group(ui, &theme, "Image", |ui| {
                bool_toggle(ui, &mut self.options_draft, "ClassicGraphics", "Classic Graphics");
                enum_combo(ui, &mut self.options_draft, "MSAA", "MSAA", MSAA_ITEMS);
                enum_combo(
                    ui,
                    &mut self.options_draft,
                    "TextureFilter",
                    "Texture Filtering",
                    TEXTURE_FILTER_ITEMS,
                );
                int_slider(ui, &mut self.options_draft, "Anisotropy", "Anisotropy", 0..=16);
                bool_toggle(ui, &mut self.options_draft, "MapLight", "Sky And Ground Light");
                bool_toggle(ui, &mut self.options_draft, "TeamGlow", "Team Color Glow");
                bool_toggle(ui, &mut self.options_draft, "Atmosphere", "Atmosphere");
            }),
            _ => {}
        });
        Self::settings_row(ui, |i, ui| {
            if i == 0 {
                Self::show_settings_group(ui, &theme, "Light And Glow", |ui| {
                    enum_combo(
                        ui,
                        &mut self.options_draft,
                        "LightingStyle",
                        "Lighting",
                        LIGHTING_ITEMS,
                    );
                    enum_combo(ui, &mut self.options_draft, "Bloom", "Bloom", BLOOM_ITEMS);
                    bool_toggle(ui, &mut self.options_draft, "UseLightMap", "Ground Pattern");
                    bool_toggle(
                        ui,
                        &mut self.options_draft,
                        "HeatEffects",
                        "Warm Light and Haze",
                    );
                    enum_combo(
                        ui,
                        &mut self.options_draft,
                        "WaterStyle",
                        "Water Style",
                        WATER_STYLE_ITEMS,
                    );
                    enum_combo(
                        ui,
                        &mut self.options_draft,
                        "CloudStyle",
                        "Cloud Style",
                        CLOUD_STYLE_ITEMS,
                    );
                });
            }
        });
    }

    fn show_effects_tab(&mut self, ui: &mut egui::Ui) {
        let theme = self.launcher_theme.clone();
        Self::settings_row(ui, |i, ui| match i {
            0 => Self::show_settings_group(ui, &theme, "Shadows", |ui| {
                enum_combo(
                    ui,
                    &mut self.options_draft,
                    "ShadowQuality",
                    "Shadow Quality",
                    SHADOW_QUALITY_ITEMS,
                );
                bool_toggle(ui, &mut self.options_draft, "UseShadowVolumes", "Cast Shadows");
                bool_toggle(ui, &mut self.options_draft, "UseShadowDecals", "Flat Shadows");
                bool_toggle(ui, &mut self.options_draft, "UseCloudMap", "Cloud Shadows");
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "UseShadowVolumesForSkins",
                    "Infantry Shadows",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "ShadowsForProjectiles",
                    "Missile Shadows",
                );
                bool_toggle(ui, &mut self.options_draft, "ShadowsForProps", "Scenery Shadows");
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "ShadowsForParticles",
                    "Smoke Shadows",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "VolumetricSmokeShadows",
                    "Volumetric Smoke",
                );
            }),
            1 => Self::show_settings_group(ui, &theme, "Extras", |ui| {
                bool_toggle(ui, &mut self.options_draft, "ShowTrees", "Trees And Bushes");
                bool_toggle(ui, &mut self.options_draft, "ShowSoftWaterEdge", "Soft Shorelines");
                bool_toggle(ui, &mut self.options_draft, "WaterFoam", "Water Foam");
                bool_toggle(ui, &mut self.options_draft, "GroundMarks", "Battle Marks");
                bool_toggle(ui, &mut self.options_draft, "HemiAmbient", "Sky And Ground Light");
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "AmbientOcclusion",
                    "Ambient Occlusion",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "InternalHdr",
                    "Internal HDR Tone Mapping",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "ExtraAnimations",
                    "Building Scaffolding",
                );
                bool_toggle(ui, &mut self.options_draft, "TreeSway", "Swaying Trees");
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "BuildingOcclusion",
                    "Units Behind Buildings",
                );
            }),
            _ => {}
        });
        Self::settings_row(ui, |i, ui| {
            if i == 0 {
                Self::show_settings_group(ui, &theme, "Smoke And Particles", |ui| {
                    int_slider(
                        ui,
                        &mut self.options_draft,
                        "MaxParticleCount",
                        "Particle Limit",
                        100..=5000,
                    );
                    enum_combo(ui, &mut self.options_draft, "Smoke", "Smoke", SMOKE_ITEMS);
                    bool_toggle(
                        ui,
                        &mut self.options_draft,
                        "ParticleBounce",
                        "Particles Hit The Ground",
                    );
                    bool_toggle(
                        ui,
                        &mut self.options_draft,
                        "SmokeFireLighting",
                        "Smoke Lit By Fire",
                    );
                    bool_toggle(ui, &mut self.options_draft, "Firelight", "Firelight");
                    bool_toggle(
                        ui,
                        &mut self.options_draft,
                        "DebrisTrails",
                        "Explosion Debris Trails",
                    );
                    bool_toggle(ui, &mut self.options_draft, "Weather", "Weather");
                    bool_toggle(ui, &mut self.options_draft, "WaterSplashes", "Water Splashes");
                });
            }
        });
    }

    fn show_water_tab(&mut self, ui: &mut egui::Ui) {
        let theme = self.launcher_theme.clone();
        Self::settings_row(ui, |i, ui| match i {
            0 => Self::show_settings_group(ui, &theme, "Modern Water", |ui| {
                enum_combo(
                    ui,
                    &mut self.options_draft,
                    "WaterFftResolution",
                    "FFT Resolution",
                    WATER_FFT_ITEMS,
                );
                enum_combo(
                    ui,
                    &mut self.options_draft,
                    "WaterRefractionQuality",
                    "Refraction Quality",
                    WATER_REFRACTION_ITEMS,
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "MapAwareWaveHeading",
                    "Map-Aware Wave Heading",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "UnderwaterClarity",
                    "Underwater Clarity",
                );
            }),
            1 => Self::show_settings_group(ui, &theme, "Reflections", |ui| {
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "WaterReflectionEnabled",
                    "Water Reflection",
                );
                enum_combo(
                    ui,
                    &mut self.options_draft,
                    "WaterReflection",
                    "Reflection",
                    WATER_REFLECTION_ITEMS,
                );
                enum_combo(
                    ui,
                    &mut self.options_draft,
                    "WaterReflectionDetail",
                    "Reflection Detail",
                    WATER_REFLECTION_DETAIL_ITEMS,
                );
            }),
            _ => {}
        });
    }

    fn show_audio_tab(&mut self, ui: &mut egui::Ui) {
        let theme = self.launcher_theme.clone();
        Self::settings_row(ui, |i, ui| match i {
            0 => Self::show_settings_group(ui, &theme, "Volume", |ui| {
                int_slider(
                    ui,
                    &mut self.options_draft,
                    "MasterVolume",
                    "Master Volume",
                    0..=100,
                );
                int_slider(
                    ui,
                    &mut self.options_draft,
                    "SFXVolume",
                    "Sound FX Volume",
                    0..=100,
                );
                int_slider(
                    ui,
                    &mut self.options_draft,
                    "SFX3DVolume",
                    "3D Sound FX Volume",
                    0..=100,
                );
                int_slider(
                    ui,
                    &mut self.options_draft,
                    "VoiceVolume",
                    "Voice Volume",
                    0..=100,
                );
                int_slider(
                    ui,
                    &mut self.options_draft,
                    "AmbientVolume",
                    "Ambient Volume",
                    0..=100,
                );
            }),
            1 => Self::show_settings_group(ui, &theme, "Music", |ui| {
                int_slider(
                    ui,
                    &mut self.options_draft,
                    "MusicVolume",
                    "Music Volume",
                    0..=100,
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "DynamicMusic",
                    "Music Follows The Fight",
                );
            }),
            _ => {}
        });
        Self::settings_row(ui, |i, ui| {
            if i == 0 {
                Self::show_settings_group(ui, &theme, "Output", |ui| {
                    audio_device_combo(ui, &theme, &mut self.options_draft);
                    enum_combo(
                        ui,
                        &mut self.options_draft,
                        "SpeakerType",
                        "Speaker Setup",
                        SPEAKER_TYPE_ITEMS,
                    );
                    bool_toggle(
                        ui,
                        &mut self.options_draft,
                        "MuteInBackground",
                        "Mute In Background",
                    );
                    bool_toggle(ui, &mut self.options_draft, "LegacySound", "Legacy Sound");
                });
            }
        });
    }

    fn show_controls_tab(&mut self, ui: &mut egui::Ui) {
        let theme = self.launcher_theme.clone();
        Self::settings_row(ui, |i, ui| match i {
            0 => Self::show_settings_group(ui, &theme, "Camera", |ui| {
                int_slider(
                    ui,
                    &mut self.options_draft,
                    "ScrollFactor",
                    "Camera Scroll Speed",
                    0..=100,
                );
                int_slider(
                    ui,
                    &mut self.options_draft,
                    "ZoomSpeed",
                    "Zoom Speed",
                    25..=300,
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "IsometricCamera",
                    "Isometric Camera",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "WheelZoomToCursor",
                    "Zoom To Cursor",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "OpenAtMaxZoom",
                    "Start Zoomed Out",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "CameraSnapTo45",
                    "Snap Camera Rotation",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "EdgeScrollInWindowedMode",
                    "Edge Scroll In A Window",
                );
                bool_toggle(ui, &mut self.options_draft, "CameraShake", "Camera Shake");
            }),
            1 => Self::show_settings_group(ui, &theme, "Mouse And Orders", |ui| {
                int_slider(
                    ui,
                    &mut self.options_draft,
                    "DragTolerance",
                    "Drag Threshold",
                    2..=50,
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "UseAlternateMouse",
                    "Alternate Mouse Setup",
                );
                bool_toggle(ui, &mut self.options_draft, "Retaliation", "Retaliation");
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "UseDoubleClickAttackMove",
                    "Double Click Guard",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "FormationDrag",
                    "Drag Out A Formation",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "DrawScrollAnchor",
                    "Draw Scroll Anchor",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "MoveScrollAnchor",
                    "Move Scroll Anchor",
                );
            }),
            _ => {}
        });
        Self::settings_row(ui, |i, ui| match i {
            0 => Self::show_settings_group(ui, &theme, "Building Placement", |ui| {
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "BuildGrid",
                    "Grid Building Placement",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "BuildSnapTo45",
                    "Snap Building Rotation",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "BuildSnapToNeighbour",
                    "Snap To Nearby Buildings",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "BuildNudge",
                    "Nudge Blocked Placement",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "BuildWithoutWorker",
                    "Build Without A Worker",
                );
            }),
            1 => Self::show_settings_group(ui, &theme, "Input", |ui| {
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "ChromaLighting",
                    "Razer Chroma Lighting",
                );
            }),
            _ => {}
        });
    }

    fn show_interface_tab(&mut self, ui: &mut egui::Ui) {
        let theme = self.launcher_theme.clone();
        Self::settings_row(ui, |i, ui| match i {
            0 => {
                let layout_before = self.options_draft.get_i32("HudLayout").unwrap_or(0);
                Self::show_settings_group(ui, &theme, "HUD", |ui| {
                enum_combo(
                    ui,
                    &mut self.options_draft,
                    "HudLayout",
                    "Layout",
                    HUD_LAYOUT_ITEMS,
                );
                enum_combo(
                    ui,
                    &mut self.options_draft,
                    "HudWidth",
                    "HUD Width",
                    HUD_WIDTH_ITEMS,
                );
                bool_toggle(ui, &mut self.options_draft, "ShowNetBox", "Info Box");
                int_slider(
                    ui,
                    &mut self.options_draft,
                    "MinimapSize",
                    "Minimap Size",
                    100..=200,
                );
                bool_toggle(ui, &mut self.options_draft, "HitFlash", "Hit Flash");
                bool_toggle(ui, &mut self.options_draft, "DamageNumbers", "Damage Numbers");
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "IdleWorkerCamera",
                    "Jump To Idle Worker",
                );
                });
                if self.options_draft.get_i32("HudLayout").unwrap_or(0) != layout_before {
                    // Same as the in-game Hotkeys page: layout picks Classic vs Red Alert keys.
                    self.reload_hotkey_catalog();
                    self.reload_hotkeys_for_scheme();
                }
            }
            1 => Self::show_settings_group(ui, &theme, "Battlefield", |ui| {
                enum_combo(
                    ui,
                    &mut self.options_draft,
                    "HealthBars",
                    "Health Bars",
                    HEALTH_BARS_ITEMS,
                );
                enum_combo(
                    ui,
                    &mut self.options_draft,
                    "HealthBarColors",
                    "Health Bar Color",
                    HEALTH_BAR_COLORS_ITEMS,
                );
                enum_combo(
                    ui,
                    &mut self.options_draft,
                    "PlayerColors",
                    "Player Colors",
                    PLAYER_COLORS_ITEMS,
                );
                bool_toggle(ui, &mut self.options_draft, "OrderLines", "Order Lines");
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "AircraftAltitudeLine",
                    "Aircraft Altitude Lines",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "SelectionOutlines",
                    "Selection Outlines",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "EmptyBuildingPips",
                    "Empty Building Slots",
                );
            }),
            _ => {}
        });
        Self::settings_row(ui, |i, ui| match i {
            0 => {
                let lang_before = self.options_draft.get_i32("TextLanguage").unwrap_or(0);
                Self::show_settings_group(ui, &theme, "Game Speed And Language", |ui| {
                    enum_combo(
                        ui,
                        &mut self.options_draft,
                        "MissionGameSpeed",
                        "Game Speed In Missions",
                        GAME_SPEED_ITEMS,
                    );
                    enum_combo(
                        ui,
                        &mut self.options_draft,
                        "TextLanguage",
                        "Text Language",
                        TEXT_LANGUAGE_ITEMS,
                    );
                });
                if self.options_draft.get_i32("TextLanguage").unwrap_or(0) != lang_before {
                    self.reload_hotkey_catalog();
                }
            }
            1 => Self::show_settings_group(ui, &theme, "Replays", |ui| {
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "SaveCameraInReplays",
                    "Record My Camera",
                );
                bool_toggle(
                    ui,
                    &mut self.options_draft,
                    "UseCameraInReplays",
                    "Follow Recorded Camera",
                );
            }),
            _ => {}
        });
    }

    fn show_network_tab(&mut self, ui: &mut egui::Ui) {
        let theme = self.launcher_theme.clone();
        Self::settings_row(ui, |i, ui| match i {
            0 => Self::show_settings_group(ui, &theme, "Addresses", |ui| {
                string_field(ui, &mut self.options_draft, "OnlineIPAddress", "Online IP");
                string_field(ui, &mut self.options_draft, "LANIPAddress", "LAN IP");
            }),
            1 => Self::show_settings_group(ui, &theme, "Firewall", |ui| {
                string_field(
                    ui,
                    &mut self.options_draft,
                    "FirewallPortOverride",
                    "Firewall Port Override",
                );
                if ui.button("Refresh Firewall State").clicked() {
                    self.status_message =
                        "Firewall refresh is not available in launcher yet.".to_string();
                }
                bool_toggle(ui, &mut self.options_draft, "SendDelay", "Send Delay");
            }),
            _ => {}
        });
        Self::settings_row(ui, |i, ui| {
            if i == 0 {
                Self::show_settings_group(ui, &theme, "Proxy", |ui| {
                    string_field(ui, &mut self.options_draft, "HTTPProxy", "HTTP Proxy");
                });
            }
        });
    }

    /// Same order as OptionsMenuHotkeys `bindingOf`: player override → launcher part → row default.
    fn binding_of(&self, id: &str) -> HotkeyBinding {
        if let Some(b) = self.hotkeys_draft.commands.get(id) {
            return b.clone();
        }
        if let Some(b) = self.hotkeys_draft.launcher_commands.get(id) {
            return b.clone();
        }
        self.hotkey_catalog
            .rows
            .iter()
            .find(|r| r.id == id)
            .map(|r| r.binding.clone())
            .unwrap_or_default()
    }

    /// Player button letters over the launcher-part letters (OptionsMenuHotkeys `buttonKeys`).
    fn merged_button_keys(&self) -> std::collections::BTreeMap<String, String> {
        let mut keys = self.hotkeys_draft.launcher_buttons.clone();
        for (name, letter) in &self.hotkeys_draft.buttons {
            keys.insert(name.clone(), letter.clone());
        }
        keys
    }

    fn command_changed(&self, id: &str) -> bool {
        self.hotkeys_draft.commands.contains_key(id)
    }

    fn button_changed(&self, id: &str) -> bool {
        self.hotkeys_draft.buttons.contains_key(id)
    }

    fn same_chord_names(&self, id: &str) -> Vec<String> {
        let binding = self.binding_of(id);
        self.command_chord_owners(id, &binding)
            .into_iter()
            .map(|(_, name)| name)
            .collect()
    }

    fn command_chord_owners(
        &self,
        except_id: &str,
        binding: &HotkeyBinding,
    ) -> Vec<(String, String)> {
        if binding.is_empty() {
            return Vec::new();
        }
        let mut others = Vec::new();
        for (_, row) in self.hotkey_catalog.list_rows() {
            if row.id == except_id || !can_clash(except_id, &row.id) {
                continue;
            }
            if self.binding_of(&row.id) == *binding {
                others.push((row.id.clone(), row.display_name()));
            }
        }
        others
    }

    fn bare_letter_from_binding(binding: &HotkeyBinding) -> Option<char> {
        if binding.modifiers != "NONE"
            || binding.key.len() != 5
            || !binding.key.starts_with("KEY_")
        {
            return None;
        }
        let ch = binding.key.as_bytes()[4] as char;
        ch.is_ascii_alphanumeric()
            .then_some(ch.to_ascii_uppercase())
    }

    /// Whether this bar button has a player/launcher letter override (not fixed-order default).
    fn button_letter_is_assigned(&self, file_id: &str, button_name: &str) -> bool {
        let lower = button_name.to_ascii_lowercase();
        self.merged_button_keys().keys().any(|k| {
            k == file_id || k.eq_ignore_ascii_case(button_name) || k.to_ascii_lowercase() == lower
        })
    }

    /// Bar buttons on the open bar already showing this letter (current draft; no pending edit).
    /// `player_assigned_only`: skip fixed-order defaults (combat drop on C, …) so command assign
    /// matches in-game Options — those defaults are not listed as command bindings.
    fn bar_letter_binding_owners(
        &self,
        except_id: Option<&str>,
        letter: char,
        player_assigned_only: bool,
    ) -> Vec<(String, String)> {
        let Some(object) = self.selected_bar_object() else {
            return Vec::new();
        };
        let merged = self.merged_button_keys();
        let keys = button_keys_from_draft(merged.iter());
        let scheme = self.hotkey_scheme();
        let fixed = self.hotkeys_draft.fixed_order_keys;
        let grid = self.hotkeys_draft.command_bar_grid;
        let mut others = Vec::new();
        for slot in 0..command_bar::BAR_SLOTS {
            let Some(button) = object.slots[slot].as_ref() else {
                continue;
            };
            let file_id = file_button_name(&button.name);
            if except_id == Some(file_id.as_str()) {
                continue;
            }
            let slot_letter = bar_letter_for_slot(
                object, slot, &keys, scheme, fixed, grid,
            );
            if slot_letter != letter {
                continue;
            }
            if player_assigned_only && !self.button_letter_is_assigned(&file_id, &button.name) {
                continue;
            }
            others.push((file_id, button.display_name.clone()));
        }
        others
    }

    /// Commands whose binding is this bare letter chord (button capture; any non–bar-only row).
    fn command_letter_chord_owners(&self, letter: char) -> Vec<(String, String)> {
        let binding = HotkeyBinding::new(&format!("KEY_{letter}"), "NONE");
        let mut others = Vec::new();
        for (_, row) in self.hotkey_catalog.list_rows() {
            if row.bar_only {
                continue;
            }
            if self.binding_of(&row.id) == binding {
                others.push((row.id.clone(), row.display_name()));
            }
        }
        others
    }

    fn button_letter_bar_owners(
        &self,
        except_id: &str,
        letter: char,
    ) -> Vec<(String, String)> {
        let Some(object) = self.selected_bar_object() else {
            return Vec::new();
        };
        let mut draft_buttons = self.merged_button_keys();
        draft_buttons.insert(except_id.to_string(), letter.to_string());
        let keys = button_keys_from_draft(draft_buttons.iter());
        let scheme = self.hotkey_scheme();
        let fixed = self.hotkeys_draft.fixed_order_keys;
        let grid = self.hotkeys_draft.command_bar_grid;
        let mut others = Vec::new();
        for slot in 0..command_bar::BAR_SLOTS {
            let Some(button) = object.slots[slot].as_ref() else {
                continue;
            };
            let file_id = file_button_name(&button.name);
            if file_id == except_id {
                continue;
            }
            let slot_letter = bar_letter_for_slot(
                object, slot, &keys, scheme, fixed, grid,
            );
            if slot_letter == letter {
                others.push((file_id, button.display_name.clone()));
            }
        }
        others
    }

    /// True only when the open bar shows a button whose fixed-order letter is this bare key.
    /// Combat drop's C is Chinook-only — not a wide-game reservation from the fixed-letter table alone.
    fn on_fixed_key(&self, id: &str, binding: &HotkeyBinding) -> bool {
        if id == "STOP" && binding.key == "KEY_S" {
            return false;
        }
        let Some(letter) = Self::bare_letter_from_binding(binding) else {
            return false;
        };
        let scheme = self.hotkey_scheme();
        if !scheme.fixed_letters().contains(letter) {
            return false;
        }
        let Some(object) = self.selected_bar_object() else {
            return false;
        };
        if !self.hotkeys_draft.fixed_order_keys {
            return false;
        }
        for slot in 0..command_bar::BAR_SLOTS {
            let Some(button) = object.slots[slot].as_ref() else {
                continue;
            };
            let fixed = fixed_button_key(
                &button.name.to_ascii_lowercase(),
                button.command,
                scheme,
            );
            if fixed != '\0' && fixed.eq_ignore_ascii_case(&letter) {
                return true;
            }
        }
        false
    }

    fn selected_bar_object(&self) -> Option<&command_bar::BarObject> {
        let faction = self.hotkey_bar_catalog.factions.get(self.hotkey_faction)?;
        // Object combo: buildings first then units (same order as Options fillObjects)
        let mut order: Vec<usize> = Vec::new();
        for pass in 0..2 {
            for (i, obj) in faction.objects.iter().enumerate() {
                if obj.building == (pass == 0) {
                    order.push(i);
                }
            }
        }
        let idx = *order.get(self.hotkey_object)?;
        faction.objects.get(idx)
    }

    fn bar_object_choices(&self) -> Vec<(usize, String)> {
        let Some(faction) = self.hotkey_bar_catalog.factions.get(self.hotkey_faction) else {
            return Vec::new();
        };
        let mut out = Vec::new();
        for pass in 0..2 {
            for (i, obj) in faction.objects.iter().enumerate() {
                if obj.building == (pass == 0) {
                    out.push((i, obj.name.clone()));
                }
            }
        }
        out
    }

    fn ensure_hotkey_cameo(&mut self, ctx: &egui::Context, image_name: &str) -> Option<TextureHandle> {
        if image_name.is_empty() {
            return None;
        }
        if let Some(tex) = self.hotkey_cameos.get(image_name) {
            return Some(tex.clone());
        }
        let rgba = self.hotkey_bar_catalog.cameo_rgba(image_name)?;
        let (w, h, pixels) = rgba;
        let image = ColorImage::from_rgba_unmultiplied([w, h], &pixels);
        let tex = ctx.load_texture(
            format!("hotkey-cameo-{image_name}"),
            image,
            TextureOptions::LINEAR,
        );
        self.hotkey_cameos.insert(image_name.to_string(), tex.clone());
        Some(tex)
    }

    fn refresh_hotkey_note(&mut self) {
        let can_change;
        let changed;
        let mut note;
        match self.hotkey_active {
            HotkeyActive::Commands => {
                if let Some(id) = self.selected_hotkey_command.clone() {
                    let row = self.hotkey_catalog.rows.iter().find(|r| r.id == id);
                    let binding = self.binding_of(&id);
                    changed = self.command_changed(&id);
                    can_change = true;
                    if self.hotkey_capture == HotkeyCapture::Command {
                        note = if row.map(|r| r.hold).unwrap_or(false) {
                            "Press a key, or Ctrl, Alt or Shift alone. Esc cancels.".to_string()
                        } else {
                            "Press a key, or Esc to cancel".to_string()
                        };
                    } else {
                        let chord = if binding.is_empty() {
                            "none".to_string()
                        } else {
                            chord_text(&binding)
                        };
                        note = format!(
                            "{}: {}.",
                            row.map(|r| r.display_name()).unwrap_or(id.clone()),
                            chord
                        );
                        let others = self.same_chord_names(&id);
                        if !others.is_empty() {
                            note.push_str(&format!(" Same key as {}.", others.join(", ")));
                        }
                        if changed && self.on_fixed_key(&id, &binding) {
                            note.push_str(
                                " A command bar key too: it fires with the button that has it.",
                            );
                        }
                    }
                } else {
                    can_change = false;
                    changed = false;
                    note = "Pick a command or a button, then double-click it or press Change."
                        .to_string();
                }
            }
            HotkeyActive::Buttons => {
                if let Some(id) = self.selected_hotkey_button.clone() {
                    changed = self.button_changed(&id);
                    can_change = true;
                    if self.hotkey_capture == HotkeyCapture::Button {
                        note = "Press a letter, or Esc to cancel".to_string();
                    } else if changed {
                        note = "The game's own key may differ; GAME'S KEY clears your override."
                            .to_string();
                    } else {
                        note = "Common order defaults when that button is on the bar: A attack move, S stop, G guard, Y rally, V evacuate, N sell (L under Sidebar). C is combat drop on Chinooks only; H mines/camo/switch where those buttons exist. Change moves it.".to_string();
                    }
                } else {
                    can_change = false;
                    changed = false;
                    note = "Pick a command or a button, then double-click it or press Change."
                        .to_string();
                }
            }
        }

        if self.hotkey_capture == HotkeyCapture::None {
            if let Some(object) = self.selected_bar_object() {
                let merged = self.merged_button_keys();
                let keys = button_keys_from_draft(merged.iter());
                let scheme = self.hotkey_scheme();
                for (letter, names) in bar_clashes(
                    object,
                    &keys,
                    scheme,
                    self.hotkeys_draft.fixed_order_keys,
                    self.hotkeys_draft.command_bar_grid,
                ) {
                    note.push_str(&format!(
                        " {}: {} share this key. Only one of them gets it in the game: a fixed order keeps its own, and a letter you set beats the game's.",
                        letter,
                        names.join(", ")
                    ));
                }
            }
        }

        let _ = (can_change, changed);
        self.hotkey_note = note;
    }

    fn start_hotkey_capture(&mut self) {
        match self.hotkey_active {
            HotkeyActive::Commands if self.selected_hotkey_command.is_some() => {
                self.hotkey_capture = HotkeyCapture::Command;
                self.hotkey_hold_candidate.clear();
            }
            HotkeyActive::Buttons if self.selected_hotkey_button.is_some() => {
                self.hotkey_capture = HotkeyCapture::Button;
                self.hotkey_hold_candidate.clear();
            }
            _ => return,
        }
        self.refresh_hotkey_note();
    }

    fn commit_command_binding(&mut self, binding: HotkeyBinding, back_to_game: bool) {
        let Some(id) = self.selected_hotkey_command.clone() else {
            return;
        };
        if back_to_game {
            self.hotkeys_draft.clear_command(&id);
        } else {
            self.hotkeys_draft.set_command_binding(&id, binding);
        }
        self.hotkey_capture = HotkeyCapture::None;
        self.hotkey_hold_candidate.clear();
        self.refresh_hotkey_note();
    }

    fn commit_button_letter(&mut self, letter: Option<&str>, back_to_game: bool) {
        let Some(id) = self.selected_hotkey_button.clone() else {
            return;
        };
        if back_to_game {
            self.hotkeys_draft.clear_button(&id);
        } else if let Some(letter) = letter {
            self.hotkeys_draft.set_button_letter(&id, letter);
        } else {
            self.hotkeys_draft.set_button_letter(&id, "NONE");
        }
        self.hotkey_capture = HotkeyCapture::None;
        self.hotkey_hold_candidate.clear();
        self.refresh_hotkey_note();
    }

    fn begin_hotkey_conflict(&mut self, pending: HotkeyConflictPending) {
        self.hotkey_capture = HotkeyCapture::None;
        self.hotkey_hold_candidate.clear();
        self.hotkey_conflict = Some(pending);
        self.refresh_hotkey_note();
    }

    fn try_apply_command_binding(&mut self, binding: HotkeyBinding, back_to_game: bool) {
        if back_to_game {
            self.commit_command_binding(binding, true);
            return;
        }
        let Some(id) = self.selected_hotkey_command.clone() else {
            return;
        };
        let chord_owners = self.command_chord_owners(&id, &binding);
        let on_fixed = self.on_fixed_key(&id, &binding);
        let bar_owners = Self::bare_letter_from_binding(&binding)
            .map(|ch| self.bar_letter_binding_owners(None, ch, true))
            .unwrap_or_default();
        if chord_owners.is_empty() && bar_owners.is_empty() {
            self.commit_command_binding(binding, false);
            return;
        }
        let steal_command_ids: Vec<String> = chord_owners.iter().map(|(id, _)| id.clone()).collect();
        let steal_button_ids: Vec<String> = bar_owners.iter().map(|(id, _)| id.clone()).collect();
        let mut owner_names: Vec<String> = chord_owners.iter().map(|(_, n)| n.clone()).collect();
        owner_names.extend(bar_owners.iter().map(|(_, n)| n.clone()));
        let chord_label = chord_text(&binding);
        self.begin_hotkey_conflict(HotkeyConflictPending {
            kind: PendingHotkeyKind::Command(binding),
            command_id: Some(id),
            button_id: None,
            chord_label,
            owner_names,
            steal_command_ids,
            steal_button_ids,
            on_fixed_key: on_fixed,
        });
    }

    fn try_apply_button_letter(&mut self, letter: Option<&str>, back_to_game: bool) {
        if back_to_game {
            self.commit_button_letter(letter, true);
            return;
        }
        let Some(letter) = letter else {
            self.commit_button_letter(None, false);
            return;
        };
        let ch = letter
            .chars()
            .next()
            .filter(|c| c.is_ascii_alphanumeric())
            .map(|c| c.to_ascii_uppercase())
            .unwrap_or('\0');
        if ch == '\0' {
            self.commit_button_letter(None, false);
            return;
        }
        let Some(id) = self.selected_hotkey_button.clone() else {
            return;
        };
        let bar_owners = self.button_letter_bar_owners(&id, ch);
        let command_owners = self.command_letter_chord_owners(ch);
        if bar_owners.is_empty() && command_owners.is_empty() {
            self.commit_button_letter(Some(letter), false);
            return;
        }
        let steal_button_ids: Vec<String> = bar_owners.iter().map(|(id, _)| id.clone()).collect();
        let steal_command_ids: Vec<String> = command_owners.iter().map(|(id, _)| id.clone()).collect();
        let mut owner_names: Vec<String> = bar_owners.iter().map(|(_, n)| n.clone()).collect();
        owner_names.extend(command_owners.iter().map(|(_, n)| n.clone()));
        self.begin_hotkey_conflict(HotkeyConflictPending {
            kind: PendingHotkeyKind::Button(ch),
            command_id: None,
            button_id: Some(id),
            chord_label: ch.to_string(),
            owner_names,
            steal_command_ids,
            steal_button_ids,
            on_fixed_key: false,
        });
    }

    fn confirm_hotkey_conflict_use_new(&mut self) {
        let Some(pending) = self.hotkey_conflict.take() else {
            return;
        };
        // Match in-game steal: write unbound, do not clear back to the conflicting default.
        for id in &pending.steal_command_ids {
            self.hotkeys_draft
                .set_command_binding(id, HotkeyBinding::none());
        }
        for id in &pending.steal_button_ids {
            self.hotkeys_draft.set_button_letter(id, "NONE");
        }
        match pending.kind {
            PendingHotkeyKind::Command(binding) => {
                if let Some(id) = pending.command_id {
                    self.selected_hotkey_command = Some(id);
                    self.hotkey_active = HotkeyActive::Commands;
                }
                self.commit_command_binding(binding, false);
            }
            PendingHotkeyKind::Button(ch) => {
                if let Some(id) = pending.button_id {
                    self.selected_hotkey_button = Some(id);
                    self.hotkey_active = HotkeyActive::Buttons;
                }
                let s = ch.to_string();
                self.commit_button_letter(Some(&s), false);
            }
        }
    }

    fn show_hotkey_conflict_dialog(&mut self, ctx: &egui::Context) {
        if self.hotkey_conflict.is_none() {
            return;
        }
        let theme = self.launcher_theme.clone();
        let pending = self.hotkey_conflict.as_ref().unwrap();
        let chord = pending.chord_label.clone();
        let owners = pending.owner_names.join(", ");
        let mut body = match pending.kind {
            PendingHotkeyKind::Command(_) => {
                if owners.is_empty() {
                    format!(
                        "{chord} is a command-bar fixed-order letter for this command."
                    )
                } else {
                    format!("{chord} is already used by {owners}.")
                }
            }
            PendingHotkeyKind::Button(_) => {
                format!("Letter {chord} is already used on this command bar by {owners}.")
            }
        };
        if pending.on_fixed_key {
            body.push_str(
                " The command bar may still use the same letter on its buttons.",
            );
        }

        let mut keep_old = false;
        let mut use_new = false;
        egui::Window::new("Hotkey conflict")
            .collapsible(false)
            .resizable(false)
            .default_width(420.0)
            .anchor(egui::Align2::CENTER_CENTER, [0.0, 0.0])
            .frame(theme::content_overlay_frame(&theme))
            .show(ctx, |ui| {
                ui.label(
                    RichText::new(&body)
                        .color(egui::Color32::from_rgb(230, 232, 236))
                        .size(13.0),
                );
                ui.add_space(12.0);
                ui.horizontal(|ui| {
                    if ui
                        .add(theme::accent_button_compact("Keep Old", &theme, 100.0))
                        .clicked()
                    {
                        keep_old = true;
                    }
                    if ui
                        .add(theme::accent_button_compact("Use New", &theme, 100.0))
                        .clicked()
                    {
                        use_new = true;
                    }
                });
            });

        if keep_old {
            self.hotkey_conflict = None;
            self.refresh_hotkey_note();
        } else if use_new {
            self.confirm_hotkey_conflict_use_new();
        }
    }

    fn egui_key_to_name(key: egui::Key) -> Option<&'static str> {
        use egui::Key;
        Some(match key {
            Key::Escape => "KEY_ESC",
            Key::Backspace => "KEY_BACKSPACE",
            Key::Enter => "KEY_ENTER",
            Key::Space => "KEY_SPACE",
            Key::Tab => "KEY_TAB",
            Key::F1 => "KEY_F1",
            Key::F2 => "KEY_F2",
            Key::F3 => "KEY_F3",
            Key::F4 => "KEY_F4",
            Key::F5 => "KEY_F5",
            Key::F6 => "KEY_F6",
            Key::F7 => "KEY_F7",
            Key::F8 => "KEY_F8",
            Key::F9 => "KEY_F9",
            Key::F10 => "KEY_F10",
            Key::F11 => "KEY_F11",
            Key::F12 => "KEY_F12",
            Key::A => "KEY_A",
            Key::B => "KEY_B",
            Key::C => "KEY_C",
            Key::D => "KEY_D",
            Key::E => "KEY_E",
            Key::F => "KEY_F",
            Key::G => "KEY_G",
            Key::H => "KEY_H",
            Key::I => "KEY_I",
            Key::J => "KEY_J",
            Key::K => "KEY_K",
            Key::L => "KEY_L",
            Key::M => "KEY_M",
            Key::N => "KEY_N",
            Key::O => "KEY_O",
            Key::P => "KEY_P",
            Key::Q => "KEY_Q",
            Key::R => "KEY_R",
            Key::S => "KEY_S",
            Key::T => "KEY_T",
            Key::U => "KEY_U",
            Key::V => "KEY_V",
            Key::W => "KEY_W",
            Key::X => "KEY_X",
            Key::Y => "KEY_Y",
            Key::Z => "KEY_Z",
            Key::Num1 => "KEY_1",
            Key::Num2 => "KEY_2",
            Key::Num3 => "KEY_3",
            Key::Num4 => "KEY_4",
            Key::Num5 => "KEY_5",
            Key::Num6 => "KEY_6",
            Key::Num7 => "KEY_7",
            Key::Num8 => "KEY_8",
            Key::Num9 => "KEY_9",
            Key::Num0 => "KEY_0",
            Key::ArrowUp => "KEY_UP",
            Key::ArrowDown => "KEY_DOWN",
            Key::ArrowLeft => "KEY_LEFT",
            Key::ArrowRight => "KEY_RIGHT",
            Key::Home => "KEY_HOME",
            Key::End => "KEY_END",
            Key::PageUp => "KEY_PGUP",
            Key::PageDown => "KEY_PGDN",
            Key::Insert => "KEY_INS",
            Key::Delete => "KEY_DEL",
            Key::Minus => "KEY_MINUS",
            Key::Equals => "KEY_EQUAL",
            Key::OpenBracket => "KEY_LBRACKET",
            Key::CloseBracket => "KEY_RBRACKET",
            Key::Semicolon => "KEY_SEMICOLON",
            Key::Quote => "KEY_APOSTROPHE",
            Key::Backtick => "KEY_TICK",
            Key::Backslash => "KEY_BACKSLASH",
            Key::Comma => "KEY_COMMA",
            Key::Period => "KEY_PERIOD",
            Key::Slash => "KEY_SLASH",
            _ => return None,
        })
    }

    fn poll_hotkey_capture(&mut self, ctx: &egui::Context) {
        if self.hotkey_conflict.is_some()
            || self.hotkey_capture == HotkeyCapture::None
            || self.page != Page::GameSettings
            || self.settings_tab != SettingsTab::Hotkeys
        {
            return;
        }

        #[derive(Clone)]
        enum CapAction {
            Cancel,
            ButtonLetter(String),
            Command(HotkeyBinding),
            HoldTrack(String),
            HoldCommit(String),
        }

        let hold = self.hotkey_capture == HotkeyCapture::Command
            && self
                .selected_hotkey_command
                .as_ref()
                .and_then(|id| self.hotkey_catalog.rows.iter().find(|r| r.id == *id))
                .map(|r| r.hold)
                .unwrap_or(false);
        let capture = self.hotkey_capture;
        let hold_candidate = self.hotkey_hold_candidate.clone();

        let mut actions: Vec<CapAction> = Vec::new();
        ctx.input(|input| {
            for event in &input.events {
                let egui::Event::Key {
                    key,
                    pressed,
                    modifiers,
                    repeat,
                    ..
                } = event
                else {
                    continue;
                };
                if *repeat {
                    continue;
                }
                if *key == egui::Key::Escape {
                    if !*pressed {
                        actions.push(CapAction::Cancel);
                    }
                    break;
                }
                if capture == HotkeyCapture::Button {
                    if !*pressed {
                        continue;
                    }
                    if let Some(name) = Self::egui_key_to_name(*key) {
                        if name.len() == 5 && name.as_bytes()[4].is_ascii_alphanumeric() {
                            let letter = (name.as_bytes()[4] as char).to_ascii_uppercase();
                            actions.push(CapAction::ButtonLetter(letter.to_string()));
                        }
                    }
                    break;
                }
                if hold {
                    if *pressed {
                        if let Some(name) = Self::egui_key_to_name(*key) {
                            if is_key_name(name) {
                                actions.push(CapAction::Command(HotkeyBinding::new(
                                    name,
                                    modifier_name(modifiers.ctrl, modifiers.alt, modifiers.shift),
                                )));
                                break;
                            }
                        }
                    }
                    continue;
                }
                if !*pressed {
                    continue;
                }
                if let Some(name) = Self::egui_key_to_name(*key) {
                    if is_key_name(name) {
                        actions.push(CapAction::Command(HotkeyBinding::new(
                            name,
                            modifier_name(modifiers.ctrl, modifiers.alt, modifiers.shift),
                        )));
                    }
                }
                break;
            }

            if hold && actions.is_empty() {
                let mods = input.modifiers;
                let alone = if mods.ctrl && !mods.alt && !mods.shift {
                    Some("CTRL")
                } else if mods.alt && !mods.ctrl && !mods.shift {
                    Some("ALT")
                } else if mods.shift && !mods.ctrl && !mods.alt {
                    Some("SHIFT")
                } else if mods.ctrl || mods.alt || mods.shift {
                    Some("-")
                } else {
                    None
                };
                if let Some(name) = alone {
                    actions.push(CapAction::HoldTrack(name.to_string()));
                } else if !hold_candidate.is_empty() && hold_candidate != "-" {
                    actions.push(CapAction::HoldCommit(hold_candidate.clone()));
                }
            }
        });

        for action in actions {
            match action {
                CapAction::Cancel => {
                    self.hotkey_capture = HotkeyCapture::None;
                    self.hotkey_hold_candidate.clear();
                    self.refresh_hotkey_note();
                }
                CapAction::ButtonLetter(letter) => {
                    self.try_apply_button_letter(Some(&letter), false);
                }
                CapAction::Command(binding) => {
                    self.try_apply_command_binding(binding, false);
                }
                CapAction::HoldTrack(name) => {
                    if name == "-" {
                        self.hotkey_hold_candidate = "-".to_string();
                    } else if self.hotkey_hold_candidate.is_empty() {
                        self.hotkey_hold_candidate = name;
                    }
                }
                CapAction::HoldCommit(mods_name) => {
                    self.try_apply_command_binding(HotkeyBinding::new("", mods_name), false);
                }
            }
        }
    }

    fn show_hotkeys_tab(&mut self, ui: &mut egui::Ui, ctx: &egui::Context, body_h: f32) {
        let theme = self.launcher_theme.clone();
        const EDITOR_BLOCK: f32 = 96.0;
        let list_h = (body_h - EDITOR_BLOCK).max(72.0);
        const HEADING: egui::Color32 = egui::Color32::from_rgb(72, 180, 96);
        const CHANGED: egui::Color32 = egui::Color32::from_rgb(212, 175, 55);
        const CLASH: egui::Color32 = egui::Color32::from_rgb(255, 104, 72);
        const QUIET: egui::Color32 = egui::Color32::from_rgb(120, 140, 160);
        const TEXT: egui::Color32 = egui::Color32::from_rgb(230, 232, 236);

        let mut start_capture = false;
        let mut clear_key = false;
        let mut game_key = false;
        let mut select_command: Option<String> = None;
        let mut select_button: Option<(String, usize)> = None;
        let mut double_command: Option<String> = None;
        let mut double_button: Option<(String, usize)> = None;
        let mut new_faction: Option<usize> = None;
        let mut new_object: Option<usize> = None;

        Self::settings_row(ui, |i, ui| match i {
            0 => Self::show_settings_group(ui, &theme, "Commands", |ui| {
                egui::ScrollArea::vertical()
                    .id_salt("hotkeys-commands")
                    .auto_shrink([false, false])
                    .max_height(list_h)
                    .show(ui, |ui| {
                        for category in CATEGORY_ORDER {
                            let mut headed = false;
                            for (_, row) in self.hotkey_catalog.list_rows() {
                                let own = if row.id.ends_with("_BEACON") {
                                    "INFORMATION"
                                } else {
                                    row.category.as_str()
                                };
                                let known = CATEGORY_ORDER.contains(&own);
                                let bucket = if known { own } else { "MISC" };
                                if bucket != *category {
                                    continue;
                                }
                                if !headed {
                                    ui.label(
                                        RichText::new(category_label(category))
                                            .strong()
                                            .color(HEADING),
                                    );
                                    headed = true;
                                }
                                let binding = self.binding_of(&row.id);
                                let waiting = self.hotkey_capture == HotkeyCapture::Command
                                    && self.selected_hotkey_command.as_deref() == Some(row.id.as_str());
                                let changed = self.command_changed(&row.id);
                                let clash = !self.same_chord_names(&row.id).is_empty()
                                    || (changed && self.on_fixed_key(&row.id, &binding));
                                let name_color = if changed { CHANGED } else { TEXT };
                                let chord = if waiting {
                                    "...".to_string()
                                } else if binding.is_empty() {
                                    "none".to_string()
                                } else {
                                    chord_text(&binding)
                                };
                                let chord_color = if waiting {
                                    HEADING
                                } else if clash {
                                    CLASH
                                } else if binding.is_empty() {
                                    QUIET
                                } else {
                                    TEXT
                                };
                                let selected =
                                    self.selected_hotkey_command.as_deref() == Some(row.id.as_str());
                                let response = hotkey_binding_row(
                                    ui,
                                    selected,
                                    &row.display_name(),
                                    name_color,
                                    &chord,
                                    chord_color,
                                );
                                if response.clicked() {
                                    select_command = Some(row.id.clone());
                                }
                                if response.double_clicked() {
                                    double_command = Some(row.id.clone());
                                }
                                // Paint chord tint via hover text when clash.
                                if clash {
                                    response.clone().on_hover_text(
                                        RichText::new(format!("Clash: {chord}")).color(CLASH),
                                    );
                                }
                            }
                        }
                    });
            }),
            1 => Self::show_settings_group(ui, &theme, "Command Bar", |ui| {
                let faction_names: Vec<String> = self
                    .hotkey_bar_catalog
                    .factions
                    .iter()
                    .map(|f| f.name.clone())
                    .collect();
                if faction_names.is_empty() {
                    ui.label(
                        RichText::new("No command bars loaded. Set Game Path to a Zero Hour install with INIZH.big.")
                            .color(QUIET)
                            .size(12.0),
                    );
                } else {
                    let faction_idx = self.hotkey_faction.min(faction_names.len() - 1);
                    egui::ComboBox::from_id_salt("hotkey-faction")
                        .selected_text(&faction_names[faction_idx])
                        .width(ui.available_width().min(280.0))
                        .show_ui(ui, |ui| {
                            for (i, name) in faction_names.iter().enumerate() {
                                if ui.selectable_label(i == faction_idx, name).clicked() {
                                    new_faction = Some(i);
                                }
                            }
                        });
                    let object_choices = self.bar_object_choices();
                    if !object_choices.is_empty() {
                        let obj_idx = self.hotkey_object.min(object_choices.len() - 1);
                        egui::ComboBox::from_id_salt("hotkey-object")
                            .selected_text(&object_choices[obj_idx].1)
                            .width(ui.available_width().min(280.0))
                            .show_ui(ui, |ui| {
                                for (combo_i, (_, name)) in object_choices.iter().enumerate() {
                                    if ui.selectable_label(combo_i == obj_idx, name).clicked() {
                                        new_object = Some(combo_i);
                                    }
                                }
                            });
                    }
                }

                let scheme = self.hotkey_scheme();
                let merged = self.merged_button_keys();
                let keys = button_keys_from_draft(merged.iter());
                let fixed = self.hotkeys_draft.fixed_order_keys;
                let grid = self.hotkeys_draft.command_bar_grid;
                let clash_letters: BTreeSet<char> = self
                    .selected_bar_object()
                    .map(|obj| {
                        bar_clashes(obj, &keys, scheme, fixed, grid)
                            .into_iter()
                            .map(|(c, _)| c)
                            .collect()
                    })
                    .unwrap_or_default();

                egui::ScrollArea::vertical()
                    .id_salt("hotkeys-command-bar")
                    .auto_shrink([false, false])
                    .max_height((list_h - 100.0).max(48.0))
                    .show(ui, |ui| {
                        let Some(object) = self.selected_bar_object().cloned() else {
                            return;
                        };
                        for slot in 0..command_bar::BAR_SLOTS {
                            let Some(button) = object.slots[slot].as_ref() else {
                                continue;
                            };
                            let file_id = file_button_name(&button.name);
                            let letter = bar_letter_for_slot(
                                &object, slot, &keys, scheme, fixed, grid,
                            );
                            let waiting = self.hotkey_capture == HotkeyCapture::Button
                                && self.selected_hotkey_button.as_deref() == Some(file_id.as_str())
                                && self.selected_hotkey_button_slot == Some(slot);
                            let changed = self.button_changed(&file_id);
                            let clash = letter != '\0' && clash_letters.contains(&letter);
                            let name_color = if changed { CHANGED } else { TEXT };
                            let key_text = if waiting {
                                "...".to_string()
                            } else if letter == '\0' {
                                "none".to_string()
                            } else {
                                letter.to_string()
                            };
                            let key_color = if waiting {
                                HEADING
                            } else if clash {
                                CLASH
                            } else if letter == '\0' {
                                QUIET
                            } else {
                                TEXT
                            };
                            let selected = self.selected_hotkey_button.as_deref()
                                == Some(file_id.as_str())
                                && self.selected_hotkey_button_slot == Some(slot);

                            ui.horizontal(|ui| {
                                let cameo = self.ensure_hotkey_cameo(ctx, &button.button_image);
                                let cameo_h = 22.0;
                                let cameo_w = cameo_h * 61.0 / 48.0;
                                if let Some(tex) = cameo {
                                    ui.add(
                                        egui::Image::new((tex.id(), egui::vec2(cameo_w, cameo_h)))
                                            .fit_to_exact_size(egui::vec2(cameo_w, cameo_h)),
                                    );
                                } else {
                                    let (rect, _) = ui.allocate_exact_size(
                                        egui::vec2(cameo_w, cameo_h),
                                        egui::Sense::hover(),
                                    );
                                    ui.painter().rect_filled(
                                        rect,
                                        0.0,
                                        egui::Color32::from_rgb(40, 44, 52),
                                    );
                                }
                                let response = hotkey_binding_row(
                                    ui,
                                    selected,
                                    &button.display_name,
                                    name_color,
                                    &key_text,
                                    key_color,
                                );
                                if response.clicked() {
                                    select_button = Some((file_id.clone(), slot));
                                }
                                if response.double_clicked() {
                                    double_button = Some((file_id.clone(), slot));
                                }
                            });
                        }
                    });
                ui.separator();
                ui.horizontal(|ui| {
                    let can_change = match self.hotkey_active {
                        HotkeyActive::Commands => self.selected_hotkey_command.is_some(),
                        HotkeyActive::Buttons => self.selected_hotkey_button.is_some(),
                    };
                    let changed = match self.hotkey_active {
                        HotkeyActive::Commands => self
                            .selected_hotkey_command
                            .as_ref()
                            .is_some_and(|id| self.command_changed(id)),
                        HotkeyActive::Buttons => self
                            .selected_hotkey_button
                            .as_ref()
                            .is_some_and(|id| self.button_changed(id)),
                    };
                    let mut change = ui.add_enabled(can_change, egui::Button::new("CHANGE"));
                    if let Some(tip) = options_tooltips::for_control("hotkey:change") {
                        change = change.on_hover_text(tip);
                    }
                    if change.clicked() {
                        start_capture = true;
                    }
                    let mut clear = ui.add_enabled(can_change, egui::Button::new("NO KEY"));
                    if let Some(tip) = options_tooltips::for_control("hotkey:clear") {
                        clear = clear.on_hover_text(tip);
                    }
                    if clear.clicked() {
                        clear_key = true;
                    }
                    let mut default_btn =
                        ui.add_enabled(changed, egui::Button::new("GAME'S KEY"));
                    if let Some(tip) = options_tooltips::for_control("hotkey:default") {
                        default_btn = default_btn.on_hover_text(tip);
                    }
                    if default_btn.clicked() {
                        game_key = true;
                    }
                });
            }),
            _ => {}
        });

        ui.add_space(4.0);
        ui.label(RichText::new(&self.hotkey_note).color(QUIET).size(12.0));

        if let Some(i) = new_faction {
            self.hotkey_faction = i;
            self.hotkey_object = 0;
            self.selected_hotkey_button = None;
            self.selected_hotkey_button_slot = None;
            self.refresh_hotkey_note();
        }
        if let Some(i) = new_object {
            self.hotkey_object = i;
            self.selected_hotkey_button = None;
            self.selected_hotkey_button_slot = None;
            self.refresh_hotkey_note();
        }
        if let Some(id) = select_command {
            self.selected_hotkey_command = Some(id);
            self.selected_hotkey_button = None;
            self.selected_hotkey_button_slot = None;
            self.hotkey_active = HotkeyActive::Commands;
            if self.hotkey_capture != HotkeyCapture::None {
                self.hotkey_capture = HotkeyCapture::None;
            }
            self.refresh_hotkey_note();
        }
        if let Some((id, slot)) = select_button {
            self.selected_hotkey_button = Some(id);
            self.selected_hotkey_button_slot = Some(slot);
            self.selected_hotkey_command = None;
            self.hotkey_active = HotkeyActive::Buttons;
            if self.hotkey_capture != HotkeyCapture::None {
                self.hotkey_capture = HotkeyCapture::None;
            }
            self.refresh_hotkey_note();
        }
        if let Some(id) = double_command {
            self.selected_hotkey_command = Some(id);
            self.selected_hotkey_button = None;
            self.selected_hotkey_button_slot = None;
            self.hotkey_active = HotkeyActive::Commands;
            self.start_hotkey_capture();
        } else if let Some((id, slot)) = double_button {
            self.selected_hotkey_button = Some(id);
            self.selected_hotkey_button_slot = Some(slot);
            self.selected_hotkey_command = None;
            self.hotkey_active = HotkeyActive::Buttons;
            self.start_hotkey_capture();
        } else if start_capture {
            self.start_hotkey_capture();
        }

        if clear_key {
            match self.hotkey_active {
                HotkeyActive::Commands => {
                    self.try_apply_command_binding(HotkeyBinding::none(), false);
                }
                HotkeyActive::Buttons => {
                    self.try_apply_button_letter(None, false);
                }
            }
        }
        if game_key {
            match self.hotkey_active {
                HotkeyActive::Commands => {
                    self.try_apply_command_binding(HotkeyBinding::none(), true);
                }
                HotkeyActive::Buttons => {
                    self.try_apply_button_letter(None, true);
                }
            }
        }
    }
}

impl eframe::App for GameLauncherApp {
    fn update(&mut self, ctx: &egui::Context, _frame: &mut eframe::Frame) {
        Self::enforce_viewport_aspect(ctx);
        self.refresh_hero_texture(ctx);
        theme::apply_visuals(ctx, &self.launcher_theme);
        self.poll_hotkey_capture(ctx);
        self.poll_pending_install(ctx);
        self.poll_pending_patch(ctx);
        self.poll_running_game(ctx);

        egui::CentralPanel::default()
            .frame(egui::Frame::NONE)
            .show(ctx, |ui| {
                match self.page {
                    Page::Home => self.show_home_page(ui),
                    Page::GameSettings | Page::ModSelector => {
                        let theme = self.launcher_theme.clone();
                        let full = ui.max_rect();
                        theme::paint_page_background(
                            ui.painter(),
                            full,
                            &theme,
                            self.hero_texture.as_ref(),
                        );
                        egui::Frame::NONE
                            .inner_margin(egui::Margin::symmetric(8, 8))
                            .show(ui, |ui| {
                                match self.page {
                                    Page::GameSettings => self.show_settings_page(ui, ctx),
                                    Page::ModSelector => self.show_mod_selector_page(ui),
                                    Page::Home => {}
                                }
                                if !self.status_message.is_empty()
                                    && self.page != Page::GameSettings
                                    && self.page != Page::ModSelector
                                {
                                    ui.add_space(4.0);
                                    ui.label(
                                        RichText::new(format!("Status: {}", self.status_message))
                                            .color(theme.glow)
                                            .size(12.0),
                                    );
                                }
                            });
                    }
                }
            });

        self.show_delete_confirm(ctx);
        self.show_about_dialog(ctx);
        self.show_hotkey_conflict_dialog(ctx);
        self.show_catalog_dialog(ctx);
        self.show_patch_progress_dialog(ctx);
    }
}

/// Full-width Hotkeys list row: label on the left, binding on the far right.
fn hotkey_binding_row(
    ui: &mut egui::Ui,
    selected: bool,
    label: &str,
    label_color: egui::Color32,
    key: &str,
    key_color: egui::Color32,
) -> egui::Response {
    const GAP: f32 = 12.0;
    const PAD_X: f32 = 4.0;
    let row_h = ui.spacing().interact_size.y.max(18.0);
    let full_w = ui.available_width().max(1.0);
    let (rect, response) =
        ui.allocate_exact_size(egui::vec2(full_w, row_h), egui::Sense::click());

    let visuals = ui.style().interact_selectable(&response, selected);
    if selected || response.hovered() {
        ui.painter()
            .rect_filled(rect, visuals.corner_radius, visuals.bg_fill);
    }

    let font_id = egui::TextStyle::Body.resolve(ui.style());
    let painter = ui.painter_at(rect);
    let key_galley = painter.layout_no_wrap(key.to_owned(), font_id.clone(), key_color);
    let key_w = key_galley.size().x;
    let label_max_w = (rect.width() - PAD_X * 2.0 - key_w - GAP).max(0.0);

    let mut label_job = egui::text::LayoutJob::simple(
        label.to_owned(),
        font_id,
        label_color,
        f32::INFINITY,
    );
    label_job.wrap = egui::text::TextWrapping::truncate_at_width(label_max_w);
    let label_galley = painter.layout_job(label_job);
    let label_y = rect.center().y - label_galley.size().y * 0.5;
    painter.galley(
        egui::pos2(rect.left() + PAD_X, label_y),
        label_galley,
        label_color,
    );
    let key_y = rect.center().y - key_galley.size().y * 0.5;
    painter.galley(
        egui::pos2(rect.right() - PAD_X - key_w, key_y),
        key_galley,
        key_color,
    );

    response
}

/// Accent-bordered download progress strip (catalog dialog).
fn paint_catalog_progress(
    ui: &mut egui::Ui,
    theme: &LauncherTheme,
    fraction: f32,
    show_percent: bool,
) {
    let height = 18.0_f32;
    let width = ui.available_width().max(1.0);
    let (rect, _) = ui.allocate_exact_size(egui::vec2(width, height), egui::Sense::hover());
    let painter = ui.painter();
    painter.rect_filled(rect, 0.0, egui::Color32::from_rgb(8, 8, 10));
    painter.rect_stroke(
        rect,
        0.0,
        egui::Stroke::new(1.0_f32, theme.accent),
        egui::StrokeKind::Inside,
    );
    let fill_w = (rect.width() * fraction.clamp(0.0, 1.0)).max(0.0);
    if fill_w > 0.5 {
        let fill = egui::Rect::from_min_size(rect.min, egui::vec2(fill_w, rect.height()));
        painter.rect_filled(fill.shrink(1.0), 0.0, theme.accent);
    }
    if show_percent {
        painter.text(
            rect.center(),
            egui::Align2::CENTER_CENTER,
            format!("{:.0}%", fraction.clamp(0.0, 1.0) * 100.0),
            egui::FontId::proportional(12.0),
            egui::Color32::WHITE,
        );
    }
}

fn dynamic_image_to_color_image(image: image::DynamicImage) -> ColorImage {
    let rgba = image.to_rgba8();
    let size = [rgba.width() as usize, rgba.height() as usize];
    ColorImage::from_rgba_unmultiplied(size, rgba.as_raw())
}

fn grayscale_color_image(image: &ColorImage) -> ColorImage {
    let mut out = image.clone();
    for c in &mut out.pixels {
        let y = ((u32::from(c.r()) * 77 + u32::from(c.g()) * 150 + u32::from(c.b()) * 29) / 256)
            as u8;
        *c = egui::Color32::from_rgba_unmultiplied(y, y, y, c.a());
    }
    out
}

fn insert_banner_textures(
    ctx: &egui::Context,
    textures: &mut HashMap<String, TextureHandle>,
    key: &str,
    color: ColorImage,
) -> TextureHandle {
    let gray = grayscale_color_image(&color);
    let gray_tex = ctx.load_texture(
        format!("banner-{key}-gray"),
        gray,
        TextureOptions::LINEAR,
    );
    textures.insert(format!("{key}::gray"), gray_tex);
    let tex = ctx.load_texture(format!("banner-{key}"), color, TextureOptions::LINEAR);
    textures.insert(key.to_string(), tex.clone());
    tex
}

fn progress_fraction_shown(ui: &egui::Ui, fraction: Option<f32>) -> f32 {
    match fraction {
        Some(f) => f.clamp(0.0, 1.0),
        None => {
            let t = ui.input(|i| i.time) as f32;
            0.15 + 0.35 * (t * 2.0).sin().abs()
        }
    }
}

fn banner_cache_file(url: &str) -> PathBuf {
    let mut hasher = std::collections::hash_map::DefaultHasher::new();
    url.hash(&mut hasher);
    let ext = if url.to_ascii_lowercase().contains(".jpg")
        || url.to_ascii_lowercase().contains(".jpeg")
    {
        "jpg"
    } else {
        "png"
    };
    let mut dir = crate::config::config_file_path();
    dir.pop();
    dir.push("banner-cache");
    dir.join(format!("{:x}.{ext}", hasher.finish()))
}

fn load_remote_image_cached(url: &str) -> Option<image::DynamicImage> {
    let url = url.trim();
    if url.is_empty() {
        return None;
    }
    let cache_path = banner_cache_file(url);
    if cache_path.is_file() {
        if let Ok(image) = image::open(&cache_path) {
            return Some(image);
        }
    }
    let client = reqwest::blocking::Client::builder()
        .timeout(std::time::Duration::from_secs(20))
        .user_agent("CnCGeneralsZH-Reforged-GameLauncher/0.1")
        .build()
        .ok()?;
    let bytes = client.get(url).send().ok()?.error_for_status().ok()?.bytes().ok()?;
    let image = image::load_from_memory(&bytes).ok()?;
    if let Some(parent) = cache_path.parent() {
        let _ = fs::create_dir_all(parent);
    }
    let _ = fs::write(&cache_path, &bytes);
    Some(image)
}

fn banner_texture_from_url_cache(
    ctx: &egui::Context,
    textures: &mut HashMap<String, TextureHandle>,
    failed: &mut HashSet<String>,
    key: &str,
    url: &str,
) -> Option<TextureHandle> {
    let url = url.trim();
    if url.is_empty() {
        return None;
    }
    if let Some(tex) = textures.get(key) {
        return Some(tex.clone());
    }
    if failed.contains(url) {
        return None;
    }
    match load_remote_image_cached(url) {
        Some(image) => {
            let color = dynamic_image_to_color_image(image);
            Some(insert_banner_textures(ctx, textures, key, color))
        }
        None => {
            failed.insert(url.to_string());
            None
        }
    }
}

const RESOLUTION_PRESETS: &[&str] = &[
    "800 600",
    "1024 768",
    "1280 720",
    "1280 800",
    "1280 1024",
    "1360 768",
    "1366 768",
    "1440 900",
    "1600 900",
    "1680 1050",
    "1920 1080",
    "1920 1200",
    "2560 1440",
    "2560 1600",
    "3840 2160",
];

fn monitor_options(_ctx: &egui::Context, current: &str) -> Vec<String> {
    let mut opts = vec!["Primary".to_string()];
    if !current.is_empty()
        && current != "Primary"
        && !opts.iter().any(|o| o == current)
    {
        opts.push(current.to_string());
    }
    opts
}

fn pick_string_combo(
    ui: &mut egui::Ui,
    _theme: &LauncherTheme,
    id: &str,
    label: &str,
    ini: &mut OptionsIni,
    key: &str,
    options: &[String],
    enabled: bool,
) {
    if options.is_empty() {
        return;
    }
    let stored = ini.get_string(key).unwrap_or_default();
    let mut chosen = options
        .iter()
        .find(|o| o.eq_ignore_ascii_case(&stored))
        .cloned()
        .unwrap_or_else(|| options[0].clone());
    let before = chosen.clone();
    ui.label(label);
    let combo_w = ui.available_width().min(ui.max_rect().width()).max(1.0);
    let row = ui.add_enabled_ui(enabled, |ui| {
        egui::ComboBox::from_id_salt(id)
            .width(combo_w)
            .selected_text(&chosen)
            .show_ui(ui, |ui| {
                for opt in options {
                    ui.selectable_value(&mut chosen, opt.clone(), opt);
                }
            })
            .response
    });
    if chosen != before {
        ini.set_string(key, chosen);
    }
    if let Some(tip) = options_tooltips::for_control(key) {
        row.response.on_hover_text(tip);
    }
}

fn monitor_combo(ui: &mut egui::Ui, theme: &LauncherTheme, ctx: &egui::Context, ini: &mut OptionsIni) {
    let current = ini.get_string("Monitor").unwrap_or_default();
    let options = monitor_options(ctx, &current);
    pick_string_combo(
        ui,
        theme,
        "combo-monitor",
        "Monitor",
        ini,
        "Monitor",
        &options,
        true,
    );
}

fn resolution_combo(ui: &mut egui::Ui, theme: &LauncherTheme, ini: &mut OptionsIni) {
    let current = ini.get_string("Resolution").unwrap_or_default();
    let mut options: Vec<String> = RESOLUTION_PRESETS.iter().map(|s| (*s).to_string()).collect();
    if !current.is_empty() && !options.iter().any(|o| o == &current) {
        options.push(current);
    }
    let window_mode = ini.get_i32("WindowMode").unwrap_or(0).clamp(0, 2);
    let borderless = window_mode == 2;
    pick_string_combo(
        ui,
        theme,
        "combo-resolution",
        "Resolution",
        ini,
        "Resolution",
        &options,
        !borderless,
    );
}

fn audio_device_combo(ui: &mut egui::Ui, theme: &LauncherTheme, ini: &mut OptionsIni) {
    let current = ini.get_string("AudioDevice").unwrap_or_default();
    let mut options = vec!["Default".to_string()];
    if !current.is_empty()
        && !current.eq_ignore_ascii_case("default")
        && !options.iter().any(|o| o == &current)
    {
        options.push(current);
    }
    pick_string_combo(
        ui,
        theme,
        "combo-audio-device",
        "Output Device",
        ini,
        "AudioDevice",
        &options,
        true,
    );
}

fn bool_toggle(ui: &mut egui::Ui, ini: &mut OptionsIni, key: &str, label: &str) {
    let default = SETTINGS_DEFAULTS
        .iter()
        .find(|(k, _)| *k == key)
        .and_then(|(_, v)| match v.to_ascii_lowercase().as_str() {
            "yes" | "true" | "1" | "on" => Some(true),
            "no" | "false" | "0" | "off" => Some(false),
            _ => None,
        })
        .unwrap_or(false);
    let mut value = ini.get_bool(key).unwrap_or(default);
    let mut response = ui.checkbox(&mut value, label);
    if let Some(tip) = options_tooltips::for_control(key) {
        response = response.on_hover_text(tip);
    }
    if response.changed() {
        ini.set_bool(key, value);
        graphics_quality::mark_custom_if_quality_touched(ini, key);
    }
}

/// Checkbox whose checked state is the inverse of the stored Options.ini bool
/// (e.g. "Never Lower Detail" ↔ `DynamicLOD`).
fn inverted_bool_toggle(
    ui: &mut egui::Ui,
    ini: &mut OptionsIni,
    key: &str,
    label: &str,
    stored_default: bool,
) {
    let stored = ini.get_bool(key).unwrap_or(stored_default);
    let mut value = !stored;
    let mut response = ui.checkbox(&mut value, label);
    if let Some(tip) = options_tooltips::for_control(key) {
        response = response.on_hover_text(tip);
    }
    if response.changed() {
        ini.set_bool(key, !value);
        graphics_quality::mark_custom_if_quality_touched(ini, key);
    }
}

fn int_slider(
    ui: &mut egui::Ui,
    ini: &mut OptionsIni,
    key: &str,
    label: &str,
    range: std::ops::RangeInclusive<i32>,
) {
    let default = *range.start();
    let mut value = ini.get_i32(key).unwrap_or(default);
    ui.label(label);
    // egui Slider is horizontal: [rail of slider_width] + [value text]. Setting
    // slider_width = available_width made rail+value wider than the column, blew the
    // group Frame past VW, and clipped the section's right border (Picture/Image/etc.).
    let avail = ui.available_width().min(ui.max_rect().width()).max(1.0);
    const VALUE_RESERVE: f32 = 56.0;
    ui.spacing_mut().slider_width = (avail - VALUE_RESERVE).max(24.0);
    let mut response = ui.add(
        egui::Slider::new(&mut value, range)
            .integer()
            .trailing_fill(true)
            .handle_shape(egui::style::HandleShape::Circle),
    );
    if let Some(tip) = options_tooltips::for_control(key) {
        response = response.on_hover_text(tip);
    }
    if response.changed() {
        ini.set_i32(key, value);
        graphics_quality::mark_custom_if_quality_touched(ini, key);
    }
}

/// OptionsMenu Texture Resolution: UI = 2 - TextureReduction.
fn inverted_int_slider(
    ui: &mut egui::Ui,
    ini: &mut OptionsIni,
    key: &str,
    label: &str,
    range: std::ops::RangeInclusive<i32>,
) {
    let lo = *range.start();
    let hi = *range.end();
    let stored = ini.get_i32(key).unwrap_or(lo).clamp(lo, hi);
    let mut value = hi - (stored - lo);
    ui.label(label);
    let avail = ui.available_width().min(ui.max_rect().width()).max(1.0);
    const VALUE_RESERVE: f32 = 56.0;
    ui.spacing_mut().slider_width = (avail - VALUE_RESERVE).max(24.0);
    let mut response = ui.add(
        egui::Slider::new(&mut value, range.clone())
            .integer()
            .trailing_fill(true)
            .handle_shape(egui::style::HandleShape::Circle),
    );
    if let Some(tip) = options_tooltips::for_control(key) {
        response = response.on_hover_text(tip);
    }
    if response.changed() {
        let clamped = value.clamp(lo, hi);
        ini.set_i32(key, hi - (clamped - lo));
        graphics_quality::mark_custom_if_quality_touched(ini, key);
    }
}

fn enum_combo(ui: &mut egui::Ui, ini: &mut OptionsIni, key: &str, label: &str, entries: &[&str]) {
    let max_index = entries.len().saturating_sub(1) as i32;
    let mut index = ini.get_i32(key).unwrap_or(0).clamp(0, max_index);
    let before = index;
    ui.label(label);
    let combo_w = ui.available_width().min(ui.max_rect().width()).max(1.0);
    let response = egui::ComboBox::from_id_salt(format!("combo-{key}"))
        .width(combo_w)
        .selected_text(entries[index as usize])
        .show_ui(ui, |ui| {
            for (i, text) in entries.iter().enumerate() {
                ui.selectable_value(&mut index, i as i32, *text);
            }
        });
    if let Some(tip) = options_tooltips::for_control(key) {
        response.response.on_hover_text(tip);
    }
    if index != before {
        ini.set_i32(key, index);
        graphics_quality::mark_custom_if_quality_touched(ini, key);
    }
}

fn string_field(ui: &mut egui::Ui, ini: &mut OptionsIni, key: &str, label: &str) {
    let mut value = ini.get_string(key).unwrap_or_default();
    ui.label(label);
    let mut response = ui.text_edit_singleline(&mut value);
    if let Some(tip) = options_tooltips::for_control(key) {
        response = response.on_hover_text(tip);
    }
    if response.changed() {
        ini.set_string(key, value);
    }
}

fn detail_preset_combo(
    ui: &mut egui::Ui,
    ini: &mut OptionsIni,
    key: &str,
    label: &str,
    labels: &[&str],
    values: &[&str],
) {
    if labels.is_empty() || labels.len() != values.len() {
        return;
    }
    let current = ini
        .get_string(key)
        .unwrap_or_else(|| values[0].to_string());
    let mut index = values
        .iter()
        .position(|value| value.eq_ignore_ascii_case(&current))
        .unwrap_or(0);
    let before = index;
    ui.label(label);
    let combo_w = ui.available_width().min(ui.max_rect().width()).max(1.0);
    let response = egui::ComboBox::from_id_salt(format!("combo-{key}"))
        .width(combo_w)
        .selected_text(labels[index])
        .show_ui(ui, |ui| {
            for (i, text) in labels.iter().enumerate() {
                ui.selectable_value(&mut index, i, *text);
            }
        });
    if let Some(tip) = options_tooltips::for_control(key) {
        response.response.on_hover_text(tip);
    }
    if index != before {
        let preset = values[index].to_string();
        ini.set_string(key, preset);
        if let Some(step) = graphics_quality::preset_step(values[index]) {
            graphics_quality::apply_quality_step(ini, step, false);
        }
    }
}

fn graphics_quality_slider(ui: &mut egui::Ui, ini: &mut OptionsIni) {
    let default = graphics_quality::ANCHOR_HIGH;
    let mut step = ini
        .get_i32("GraphicsQuality")
        .unwrap_or(default)
        .clamp(0, 10);
    ui.label("Performance / Quality");
    let avail = ui.available_width().min(ui.max_rect().width()).max(1.0);
    const VALUE_RESERVE: f32 = 56.0;
    ui.spacing_mut().slider_width = (avail - VALUE_RESERVE).max(24.0);
    let mut response = ui.add(
        egui::Slider::new(&mut step, 0..=10)
            .integer()
            .trailing_fill(true)
            .handle_shape(egui::style::HandleShape::Circle),
    );
    if let Some(tip) = options_tooltips::for_control("GraphicsQuality") {
        response = response.on_hover_text(tip);
    }
    if response.changed() {
        ini.set_i32("GraphicsQuality", step);
        graphics_quality::apply_quality_step(ini, step, false);
        if let Some(preset) = graphics_quality::detail_preset_for_step(step) {
            ini.set_string("StaticGameLOD", preset);
        } else {
            ini.set_string("StaticGameLOD", "Custom");
        }
    }
}

const SETTINGS_DEFAULTS: &[(&str, &str)] = &[
    ("WindowMode", "0"),
    ("FullscreenScaling", "0"),
    ("VSync", "No"),
    ("FrameRateLimit", "0"),
    ("ShowFPS", "No"),
    ("Gamma", "50"),
    ("MenuTransitionSpeed", "100"),
    ("DetailedModels", "Yes"),
    ("HDTextures", "Yes"),
    ("FullDetailAtDistance", "Yes"),
    ("ClassicGraphics", "No"),
    ("MasterVolume", "100"),
    ("SFXVolume", "100"),
    ("VoiceVolume", "100"),
    ("MusicVolume", "50"),
    ("AmbientVolume", "80"),
    ("TextLanguage", "0"),
];
