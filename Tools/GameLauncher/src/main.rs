#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod app;
mod big_archive;
mod catalog;
mod command_bar;
mod command_catalog;
mod config;
mod game_files;
mod download;
mod exe_arch;
mod graphics_quality;
mod theme;
mod import;
mod hotkeys_ini;
mod options_catalog;
mod options_ini;
mod options_tooltips;
mod patch;
mod scanner;
mod single_instance;
mod splash;
mod tray;

fn load_window_icon() -> Option<egui::IconData> {
    let path = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("icons").join("icon.ico");
    let bytes = std::fs::read(&path).ok()?;
    let image = image::load_from_memory(&bytes).ok()?.into_rgba8();
    let (width, height) = image.dimensions();
    Some(egui::IconData {
        rgba: image.into_raw(),
        width,
        height,
    })
}

fn main() {
    // egui/winit must own the main thread on Windows. Tauri remains the Cargo/bundle
    // host (build.rs + tauri.conf.json); the interactive UI is pure Rust egui.
    // Single-instance uses a named mutex (same idea as tauri-plugin-single-instance)
    // because there is no Tauri Builder runtime to register that plugin on.
    let _single_instance = match single_instance::try_acquire() {
        Some(guard) => guard,
        None => {
            single_instance::focus_existing();
            return;
        }
    };

    let mut viewport = egui::ViewportBuilder::default()
        .with_inner_size([800.0, 600.0])
        .with_min_inner_size([theme::MIN_INNER_WIDTH, theme::MIN_INNER_HEIGHT])
        .with_title("Generals 64bit");
    if let Some(icon) = load_window_icon() {
        viewport = viewport.with_icon(icon);
    }

    let options = eframe::NativeOptions {
        viewport,
        centered: true,
        ..Default::default()
    };

    if let Err(err) = eframe::run_native(
        "Generals 64bit",
        options,
        Box::new(|_cc| Ok(Box::new(app::GameLauncherApp::new()))),
    ) {
        eprintln!("egui failed: {err}");
        std::process::exit(1);
    }
}
