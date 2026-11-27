use crate::config::{mods_library_path, AppConfig, ModSelection, WindowMode};
use crate::hotkeys_ini::{hotkeys_ini_path, HotkeysIni, DEFAULT_BUTTON_IDS, DEFAULT_COMMAND_IDS};
use crate::options_catalog::*;
use crate::import::{import_mod_auto, import_variant};
use crate::options_ini::{options_ini_path, OptionsIni};
use crate::options_tooltips;
use crate::scanner::{scan_glm_library, ModEntry, VariantEntry};
use crate::splash;
use crate::theme::{self, LauncherTheme};
use eframe::egui;
use egui::{ColorImage, RichText, TextureHandle, TextureOptions};
use rfd::FileDialog;
use std::cell::Cell;
use std::collections::{BTreeSet, HashMap};
use std::fs;
use std::path::{Path, PathBuf};
use std::process::Command;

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

#[derive(Clone)]
enum DeleteTarget {
    Mod { name: String, path: PathBuf },
    Patch { label: String, path: PathBuf },
    Addon { label: String, path: PathBuf },
}

pub struct ModManagerApp {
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
    banner_textures: HashMap<String, TextureHandle>,
    launcher_theme: LauncherTheme,
    options_saved: OptionsIni,
    options_draft: OptionsIni,
    hotkeys_saved: HotkeysIni,
    hotkeys_draft: HotkeysIni,
    selected_hotkey_command: Option<String>,
    selected_hotkey_button: Option<String>,
    hotkey_edit_value: String,
    delete_target: Option<DeleteTarget>,
    show_about: bool,
}

impl ModManagerApp {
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
            banner_textures: HashMap::new(),
            launcher_theme: theme::fallback_theme(),
            options_saved: OptionsIni::default(),
            options_draft: OptionsIni::default(),
            hotkeys_saved: HotkeysIni::default(),
            hotkeys_draft: HotkeysIni::default(),
            selected_hotkey_command: None,
            selected_hotkey_button: None,
            hotkey_edit_value: String::new(),
            delete_target: None,
            show_about: false,
        };
        app.refresh_scan();
        app.reload_settings_files();
        app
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

    fn target_label(&self) -> String {
        match (&self.selected_mod, &self.selected_version) {
            (Some(mod_name), Some(version)) => format!("{mod_name} · {version}"),
            _ => "Retail".to_string(),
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
        self.refresh_scan();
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

    fn refresh_hero_texture(&mut self, ctx: &egui::Context) {
        let Some(game_dir) = self.current_game_dir() else {
            if self.hero_source.is_some() || self.hero_texture.is_some() {
                self.hero_source = None;
                self.hero_texture = None;
                self.reset_launcher_theme(ctx);
            }
            return;
        };
        let selected_version = self.selected_version_path();
        let source = splash::resolve_splash(&game_dir, selected_version);
        if source == self.hero_source {
            return;
        }
        self.hero_source = source.clone();

        let Some(source) = source else {
            self.hero_texture = None;
            self.reset_launcher_theme(ctx);
            return;
        };

        match splash::load_hero_splash(&source) {
            Ok(image) => {
                self.launcher_theme = theme::sample_from_image(&image);
                theme::apply_visuals(ctx, &self.launcher_theme);
                let color = dynamic_image_to_color_image(image);
                self.hero_texture = Some(ctx.load_texture(
                    format!("hero-{}", source.display()),
                    color,
                    TextureOptions::LINEAR,
                ));
            }
            Err(_) => {
                self.hero_texture = None;
                self.reset_launcher_theme(ctx);
            }
        }
    }

    fn reset_launcher_theme(&mut self, ctx: &egui::Context) {
        self.launcher_theme = theme::fallback_theme();
        theme::apply_visuals(ctx, &self.launcher_theme);
    }

    fn launch_game(&mut self) {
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
            Ok(_) => {
                self.save_current_selection();
                match self.config.save() {
                    Ok(()) => self.status_message = "Game process started".to_string(),
                    Err(err) => {
                        self.status_message = format!("Game started, config save failed: {err}")
                    }
                }
            }
            Err(err) => {
                self.status_message = format!("Launch failed: {err}");
            }
        }
    }

    fn reload_settings_files(&mut self) {
        match OptionsIni::load_from(options_ini_path()) {
            Ok(ini) => {
                self.options_saved = ini.clone();
                self.options_draft = ini;
            }
            Err(err) => {
                self.status_message = format!("Options.ini load failed: {err}");
                self.options_saved = OptionsIni::default();
                self.options_draft = OptionsIni::default();
            }
        }

        match HotkeysIni::load_from(hotkeys_ini_path()) {
            Ok(ini) => {
                self.hotkeys_saved = ini.clone();
                self.hotkeys_draft = ini;
            }
            Err(err) => {
                self.status_message = format!("Hotkeys.ini load failed: {err}");
                self.hotkeys_saved = HotkeysIni::default();
                self.hotkeys_draft = HotkeysIni::default();
            }
        }

        self.selected_hotkey_command = self
            .hotkeys_draft
            .commands
            .keys()
            .next()
            .cloned()
            .or_else(|| DEFAULT_COMMAND_IDS.first().map(|s| (*s).to_string()));
        self.selected_hotkey_button = self
            .hotkeys_draft
            .buttons
            .keys()
            .next()
            .cloned()
            .or_else(|| DEFAULT_BUTTON_IDS.first().map(|s| (*s).to_string()));
        self.hotkey_edit_value.clear();
    }

    fn reset_options_defaults(&mut self) {
        for (key, value) in SETTINGS_DEFAULTS {
            self.options_draft.set_string(key, *value);
        }
        self.hotkeys_draft = HotkeysIni::default();
    }

    fn accept_options_changes(&mut self) {
        let options_path = options_ini_path();
        let hotkeys_path = hotkeys_ini_path();
        if let Err(err) = self.options_draft.save_to(&options_path) {
            self.status_message = format!("Options.ini save failed: {err}");
            return;
        }
        if let Err(err) = self.hotkeys_draft.save_to(&hotkeys_path) {
            self.status_message = format!("Hotkeys.ini save failed: {err}");
            return;
        }

        self.options_saved = self.options_draft.clone();
        self.hotkeys_saved = self.hotkeys_draft.clone();
        self.sync_window_mode_from_options();
        let _ = self.config.save();
        self.status_message = format!(
            "Saved {} and {}",
            options_path.display(),
            hotkeys_path.display()
        );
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
            if self.mod_tab != ModTab::Mods {
                self.mod_tab = ModTab::Mods;
            }
            return;
        }
        self.save_current_selection();
        self.selected_mod = Some(mod_name.to_string());
        self.load_selection_for_current_mod();
    }

    fn add_mod_from_folder(&mut self) {
        let Some(source) = FileDialog::new().set_title("Select mod folder").pick_folder() else {
            return;
        };
        let mods_root = PathBuf::from(&self.config.glm_library);
        match import_mod_auto(&source, mods_root) {
            Ok(path) => {
                self.status_message = format!("Imported mod from {}", path.display());
                self.refresh_scan();
            }
            Err(err) => self.status_message = format!("Import failed: {err}"),
        }
    }

    fn add_mod_from_file(&mut self) {
        let Some(source) = FileDialog::new()
            .add_filter("Archives", &["zip"])
            .set_title("Select mod archive")
            .pick_file()
        else {
            return;
        };
        let mods_root = PathBuf::from(&self.config.glm_library);
        match import_mod_auto(&source, mods_root) {
            Ok(path) => {
                self.status_message = format!("Imported mod from {}", path.display());
                self.refresh_scan();
            }
            Err(err) => self.status_message = format!("Import failed: {err}"),
        }
    }

    fn add_variant_from_folder(&mut self, kind: &str) {
        let Some(mod_name) = self.selected_mod.clone() else {
            return;
        };
        let Some(source) = FileDialog::new()
            .set_title(format!("Select {kind} folder"))
            .pick_folder()
        else {
            return;
        };
        self.import_variant_auto(kind, &mod_name, source);
    }

    fn add_variant_from_file(&mut self, kind: &str) {
        let Some(mod_name) = self.selected_mod.clone() else {
            return;
        };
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
        let mode_label = Self::window_mode_label(self.config.window_mode);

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
                let _ = self.config.save();
            }
        });

        theme::home_slot_ui(ui, layout.launch, |ui| {
            if ui
                .add(theme::accent_home_fixed_button(
                    "Launch",
                    &theme,
                    true,
                    layout.launch_w,
                    layout.launch_h,
                ))
                .clicked()
            {
                self.launch_game();
            }
        });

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

        egui::Window::new("Game Launcher")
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
                egui::Stroke::new(1.0, accent),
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
                let tex = ctx.load_texture(
                    format!("banner-{key}"),
                    color,
                    TextureOptions::LINEAR,
                );
                self.banner_textures.insert(key.to_string(), tex.clone());
                Some(tex)
            }
            Err(_) => None,
        }
    }

    fn show_mod_selector_page(&mut self, ui: &mut egui::Ui) {
        let theme = self.launcher_theme.clone();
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
        let variants_enabled = self.selected_mod.is_some();
        let patches_label = format!("Patches for {selected_name}");
        let addons_label = format!("Addons for {selected_name}");

        ui.horizontal_wrapped(|ui| {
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
        });
        ui.add_space(8.0);

        match self.mod_tab {
            ModTab::Mods => {
                ui.horizontal(|ui| {
                    if ui
                        .add(theme::accent_button_compact("ADD MOD!", &theme, 110.0))
                        .clicked()
                    {
                        self.add_mod_from_folder();
                    }
                    if ui
                        .add(theme::accent_button_compact("Add from files", &theme, 130.0))
                        .clicked()
                    {
                        self.add_mod_from_file();
                    }
                });
                ui.add_space(8.0);
                self.show_mod_cards(ui);
            }
            ModTab::Patches => {
                let enabled = self.selected_mod.is_some();
                ui.add_enabled_ui(enabled, |ui| {
                    ui.horizontal(|ui| {
                        if ui
                            .add(theme::accent_button_compact("ADD PATCH!", &theme, 120.0))
                            .clicked()
                        {
                            self.add_variant_from_folder("Patches");
                        }
                        if ui
                            .add(theme::accent_button_compact("Add from files", &theme, 130.0))
                            .clicked()
                        {
                            self.add_variant_from_file("Patches");
                        }
                    });
                });
                ui.add_space(8.0);
                self.show_variant_tab(ui, true);
            }
            ModTab::Addons => {
                let enabled = self.selected_mod.is_some();
                ui.add_enabled_ui(enabled, |ui| {
                    ui.horizontal(|ui| {
                        if ui
                            .add(theme::accent_button_compact("ADD ADDON!", &theme, 120.0))
                            .clicked()
                        {
                            self.add_variant_from_folder("Addons");
                        }
                        if ui
                            .add(theme::accent_button_compact("Add from files", &theme, 130.0))
                            .clicked()
                        {
                            self.add_variant_from_file("Addons");
                        }
                    });
                });
                ui.add_space(8.0);
                self.show_variant_tab(ui, false);
            }
        }
    }

    fn show_mod_cards(&mut self, ui: &mut egui::Ui) {
        let theme = self.launcher_theme.clone();
        let game_dir = self.current_game_dir();
        egui::ScrollArea::vertical().show(ui, |ui| {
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

                theme::mod_card_frame(&theme, selected).show(ui, |ui| {
                    ui.horizontal_top(|ui| {
                        ui.vertical(|ui| {
                            let title_color = if selected {
                                theme.glow
                            } else {
                                egui::Color32::WHITE
                            };
                            let title = RichText::new(&mod_entry.name).strong().color(title_color);
                            if ui.selectable_label(selected, title).clicked() {
                                self.toggle_selected_mod(&mod_entry.name);
                            }
                            ui.label(
                                RichText::new(format!("Latest Version: {latest}"))
                                    .color(egui::Color32::from_rgb(160, 168, 180))
                                    .size(12.0),
                            );
                        });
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

                    if selected
                        && self.selected_version.as_deref() != Some(local_version.as_str())
                    {
                        self.selected_version = Some(local_version.clone());
                        self.hero_source = None;
                    }

                    ui.add_space(6.0);
                    let banner_height = 120.0;
                    let (rect, response) = ui.allocate_exact_size(
                        egui::vec2(ui.available_width(), banner_height),
                        egui::Sense::click(),
                    );
                    let stroke = egui::Stroke::new(
                        if selected { 2.0_f32 } else { 1.0_f32 },
                        if selected { theme.glow } else { theme.accent },
                    );
                    ui.painter().rect_filled(rect, 0.0, egui::Color32::from_rgb(6, 8, 12));
                    ui.painter().rect_stroke(
                        rect,
                        0.0,
                        stroke,
                        egui::StrokeKind::Inside,
                    );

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
                    let painted = if let Some(splash_file) = splash_file.as_ref() {
                        let key = format!("{}::{}", mod_entry.name, splash_file.display());
                        self.banner_texture_from_path(ui.ctx(), &key, splash_file)
                            .map(|tex| {
                                theme::paint_hero_cover(ui.painter(), &tex, rect.shrink(1.0));
                            })
                            .is_some()
                    } else {
                        false
                    };
                    if !painted {
                        ui.painter().text(
                            rect.center(),
                            egui::Align2::CENTER_CENTER,
                            "Install_Final.bmp",
                            egui::FontId::proportional(16.0),
                            egui::Color32::from_rgb(120, 128, 140),
                        );
                    }

                    if response.clicked() {
                        self.toggle_selected_mod(&mod_entry.name);
                    }

                    ui.add_space(4.0);
                    let (prog_rect, _) = ui.allocate_exact_size(
                        egui::vec2(ui.available_width(), 10.0),
                        egui::Sense::hover(),
                    );
                    ui.painter()
                        .rect_filled(prog_rect, 0.0, egui::Color32::from_rgb(4, 5, 7));
                    ui.painter().rect_stroke(
                        prog_rect,
                        0.0,
                        egui::Stroke::new(1.0_f32, theme.accent),
                        egui::StrokeKind::Inside,
                    );

                    ui.add_space(4.0);
                    ui.horizontal(|ui| {
                        ui.add_enabled_ui(false, |ui| {
                            let _ = ui.add(theme::accent_button_compact("Update!", &theme, 90.0));
                            let _ = ui.add(theme::accent_button_compact(
                                "How to play online?",
                                &theme,
                                140.0,
                            ));
                            let _ = ui.add(theme::accent_button_compact("Changelog", &theme, 100.0));
                        });
                    });
                });
                ui.add_space(8.0);
            }
        });
    }

    fn show_variant_tab(&mut self, ui: &mut egui::Ui, patches: bool) {
        let theme = self.launcher_theme.clone();
        let Some(mod_entry) = self.current_mod().cloned() else {
            ui.label("Select a mod first.");
            return;
        };

        let variants = if patches {
            mod_entry.patches.clone()
        } else {
            mod_entry.addons.clone()
        };
        let mut pending_delete = None::<DeleteTarget>;

        egui::ScrollArea::vertical().show(ui, |ui| {
            for variant in &variants {
                let id = variant.id();
                theme::accent_group_frame(&theme).show(ui, |ui| {
                    ui.horizontal(|ui| {
                        let selected_set = if patches {
                            &mut self.selected_patches
                        } else {
                            &mut self.selected_addons
                        };
                        let mut enabled = selected_set.contains(&id);
                        if ui
                            .checkbox(
                                &mut enabled,
                                format!("{} / {}", variant.name, variant.version),
                            )
                            .changed()
                        {
                            if enabled {
                                selected_set.insert(id.clone());
                            } else {
                                selected_set.remove(&id);
                            }
                        }
                        if ui
                            .add(theme::accent_button_compact("Delete", &theme, 70.0))
                            .clicked()
                        {
                            pending_delete = Some(if patches {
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
        });
        if pending_delete.is_some() {
            self.delete_target = pending_delete;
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
                self.show_hotkeys_tab(ui, body_h);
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
                string_enum_combo(
                    ui,
                    &mut self.options_draft,
                    "StaticGameLOD",
                    "Detail Preset",
                    DETAIL_PRESET_ITEMS,
                    ["ULTRA", "HIGH", "MEDIUM", "LOW", "CUSTOM"].as_ref(),
                );
                int_slider(
                    ui,
                    &mut self.options_draft,
                    "GraphicsQuality",
                    "Performance / Quality",
                    0..=10,
                );
                int_slider(
                    ui,
                    &mut self.options_draft,
                    "TextureReduction",
                    "Texture Resolution",
                    0..=2,
                );
                bool_toggle(ui, &mut self.options_draft, "NoDynamicLOD", "Never Lower Detail");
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
                    bool_toggle(ui, &mut self.options_draft, "GroundLighting", "Ground Pattern");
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
                bool_toggle(ui, &mut self.options_draft, "3DShadows", "Cast Shadows");
                bool_toggle(ui, &mut self.options_draft, "2DShadows", "Flat Shadows");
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
                bool_toggle(ui, &mut self.options_draft, "ShowProps", "Trees And Bushes");
                bool_toggle(ui, &mut self.options_draft, "SmoothWater", "Soft Shorelines");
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
                        "ParticleCap",
                        "Particle Limit",
                        0..=10000,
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
            0 => Self::show_settings_group(ui, &theme, "HUD", |ui| {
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
            }),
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
            0 => Self::show_settings_group(ui, &theme, "Game Speed And Language", |ui| {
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
            }),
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

    fn show_hotkeys_tab(&mut self, ui: &mut egui::Ui, body_h: f32) {
        let theme = self.launcher_theme.clone();
        // Prefer Commands | Command Bar side-by-side; wrap only if width is tight.
        const EDITOR_BLOCK: f32 = 110.0;
        let list_h = (body_h - EDITOR_BLOCK).max(72.0);
        Self::settings_row(ui, |i, ui| match i {
            0 => Self::show_settings_group(ui, &theme, "Commands", |ui| {
                egui::ScrollArea::vertical()
                    .id_salt("hotkeys-commands")
                    .auto_shrink([false, false])
                    .max_height(list_h)
                    .show(ui, |ui| {
                        let mut command_ids = self
                            .hotkeys_draft
                            .commands
                            .keys()
                            .cloned()
                            .collect::<Vec<_>>();
                        if command_ids.is_empty() {
                            command_ids =
                                DEFAULT_COMMAND_IDS.iter().map(|s| (*s).to_string()).collect();
                        }
                        for id in command_ids {
                            let selected =
                                self.selected_hotkey_command.as_deref() == Some(id.as_str());
                            if ui.selectable_label(selected, &id).clicked() {
                                self.selected_hotkey_command = Some(id.clone());
                                self.selected_hotkey_button = None;
                                self.hotkey_edit_value = self
                                    .hotkeys_draft
                                    .commands
                                    .get(&id)
                                    .map(|c| c.key.clone())
                                    .unwrap_or_else(|| "KEY_NONE".to_string());
                            }
                        }
                    });
            }),
            1 => Self::show_settings_group(ui, &theme, "Command Bar", |ui| {
                egui::ScrollArea::vertical()
                    .id_salt("hotkeys-command-bar")
                    .auto_shrink([false, false])
                    .max_height(list_h)
                    .show(ui, |ui| {
                        let mut button_ids = self
                            .hotkeys_draft
                            .buttons
                            .keys()
                            .cloned()
                            .collect::<Vec<_>>();
                        if button_ids.is_empty() {
                            button_ids =
                                DEFAULT_BUTTON_IDS.iter().map(|s| (*s).to_string()).collect();
                        }
                        for id in button_ids {
                            let selected =
                                self.selected_hotkey_button.as_deref() == Some(id.as_str());
                            if ui.selectable_label(selected, &id).clicked() {
                                self.selected_hotkey_button = Some(id.clone());
                                self.selected_hotkey_command = None;
                                self.hotkey_edit_value = self
                                    .hotkeys_draft
                                    .buttons
                                    .get(&id)
                                    .cloned()
                                    .unwrap_or_else(|| "NONE".to_string());
                            }
                        }
                    });
                ui.separator();
                ui.label("Key (e.g. KEY_Q or Q):");
                ui.text_edit_singleline(&mut self.hotkey_edit_value);
                ui.horizontal(|ui| {
                    let mut change = ui.button("CHANGE");
                    if let Some(tip) = options_tooltips::for_control("hotkey:change") {
                        change = change.on_hover_text(tip);
                    }
                    if change.clicked() {
                        if let Some(id) = self.selected_hotkey_command.clone() {
                            self.hotkeys_draft.set_command(&id, &self.hotkey_edit_value);
                        } else if let Some(id) = self.selected_hotkey_button.clone() {
                            self.hotkeys_draft.set_button(&id, &self.hotkey_edit_value);
                        }
                    }
                    let mut clear = ui.button("CLEAR");
                    if let Some(tip) = options_tooltips::for_control("hotkey:clear") {
                        clear = clear.on_hover_text(tip);
                    }
                    if clear.clicked() {
                        if let Some(id) = self.selected_hotkey_command.clone() {
                            self.hotkeys_draft.set_command(&id, "KEY_NONE");
                            self.hotkey_edit_value = "KEY_NONE".to_string();
                        } else if let Some(id) = self.selected_hotkey_button.clone() {
                            self.hotkeys_draft.set_button(&id, "NONE");
                            self.hotkey_edit_value = "NONE".to_string();
                        }
                    }
                    let mut default_btn = ui.button("DEFAULT");
                    if let Some(tip) = options_tooltips::for_control("hotkey:default") {
                        default_btn = default_btn.on_hover_text(tip);
                    }
                    if default_btn.clicked() {
                        if let Some(id) = self.selected_hotkey_command.clone() {
                            if let Some(saved) = self.hotkeys_saved.commands.get(&id) {
                                self.hotkeys_draft.commands.insert(id, saved.clone());
                                self.hotkey_edit_value = saved.key.clone();
                            } else {
                                self.hotkeys_draft.commands.remove(&id);
                                self.hotkey_edit_value = "KEY_NONE".to_string();
                            }
                        } else if let Some(id) = self.selected_hotkey_button.clone() {
                            if let Some(saved) = self.hotkeys_saved.buttons.get(&id) {
                                self.hotkeys_draft.buttons.insert(id, saved.clone());
                                self.hotkey_edit_value = saved.clone();
                            } else {
                                self.hotkeys_draft.buttons.remove(&id);
                                self.hotkey_edit_value = "NONE".to_string();
                            }
                        }
                    }
                });
            }),
            _ => {}
        });
    }
}

impl eframe::App for ModManagerApp {
    fn update(&mut self, ctx: &egui::Context, _frame: &mut eframe::Frame) {
        Self::enforce_viewport_aspect(ctx);
        self.refresh_hero_texture(ctx);
        theme::apply_visuals(ctx, &self.launcher_theme);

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
    }
}

fn dynamic_image_to_color_image(image: image::DynamicImage) -> ColorImage {
    let rgba = image.to_rgba8();
    let size = [rgba.width() as usize, rgba.height() as usize];
    ColorImage::from_rgba_unmultiplied(size, rgba.as_raw())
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
    let mut selected = options.iter().position(|o| o == &stored).unwrap_or(0);
    let mut chosen = options[selected].clone();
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
    if let Some(idx) = options.iter().position(|o| o == &chosen) {
        selected = idx;
    }
    ini.set_string(key, options[selected].clone());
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
    let mut value = ini.get_bool(key).unwrap_or(false);
    let mut response = ui.checkbox(&mut value, label);
    if let Some(tip) = options_tooltips::for_control(key) {
        response = response.on_hover_text(tip);
    }
    if response.changed() {
        ini.set_bool(key, value);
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
    let mut response = ui.add(egui::Slider::new(&mut value, range).integer());
    if let Some(tip) = options_tooltips::for_control(key) {
        response = response.on_hover_text(tip);
    }
    if response.changed() {
        ini.set_i32(key, value);
    }
}

fn enum_combo(ui: &mut egui::Ui, ini: &mut OptionsIni, key: &str, label: &str, entries: &[&str]) {
    let max_index = entries.len().saturating_sub(1) as i32;
    let mut index = ini.get_i32(key).unwrap_or(0).clamp(0, max_index);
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
    ini.set_i32(key, index);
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

fn string_enum_combo(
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
        .unwrap_or_else(|| values[0].to_string())
        .to_ascii_uppercase();
    let mut index = values
        .iter()
        .position(|value| value.eq_ignore_ascii_case(&current))
        .unwrap_or(0);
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
    ini.set_string(key, values[index].to_string());
}

const SETTINGS_DEFAULTS: &[(&str, &str)] = &[
    ("WindowMode", "0"),
    ("FullscreenScaling", "0"),
    ("VSync", "No"),
    ("FrameRateLimit", "0"),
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
