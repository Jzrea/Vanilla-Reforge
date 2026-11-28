#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod app;
mod big_archive;
mod catalog;
mod command_catalog;
mod config;
mod download;
mod theme;
mod import;
mod hotkeys_ini;
mod options_catalog;
mod options_ini;
mod options_tooltips;
mod scanner;
mod single_instance;
mod splash;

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

    let options = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_inner_size([800.0, 600.0])
            .with_min_inner_size([theme::MIN_INNER_WIDTH, theme::MIN_INNER_HEIGHT])
            .with_title("Game Launcher"),
        centered: true,
        ..Default::default()
    };

    if let Err(err) = eframe::run_native(
        "Game Launcher",
        options,
        Box::new(|_cc| Ok(Box::new(app::ModManagerApp::new()))),
    ) {
        eprintln!("egui failed: {err}");
        std::process::exit(1);
    }
}
