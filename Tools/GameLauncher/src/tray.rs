//! System tray while the game is running (egui has no Tauri Builder for tray plugins).

use tray_icon::menu::{Menu, MenuEvent, MenuItem};
use tray_icon::{Icon, MouseButton, MouseButtonState, TrayIcon, TrayIconBuilder, TrayIconEvent};

const TOOLTIP: &str = "Generals 64bit";

pub enum TrayAction {
    Show,
    Quit,
}

pub struct LauncherTray {
    _icon: TrayIcon,
    show_id: tray_icon::menu::MenuId,
    quit_id: tray_icon::menu::MenuId,
}

impl LauncherTray {
    pub fn create() -> Result<Self, String> {
        let icon = load_tray_icon().ok_or_else(|| "Failed to load tray icon".to_string())?;

        let show = MenuItem::new("Show", true, None);
        let quit = MenuItem::new("Quit", true, None);
        let show_id = show.id().clone();
        let quit_id = quit.id().clone();

        let menu = Menu::new();
        menu.append(&show)
            .map_err(|e| format!("Tray menu append Show failed: {e}"))?;
        menu.append(&quit)
            .map_err(|e| format!("Tray menu append Quit failed: {e}"))?;

        let tray = TrayIconBuilder::new()
            .with_menu(Box::new(menu))
            .with_tooltip(TOOLTIP)
            .with_icon(icon)
            .build()
            .map_err(|e| format!("Tray icon create failed: {e}"))?;

        Ok(Self {
            _icon: tray,
            show_id,
            quit_id,
        })
    }

    /// Drain pending tray/menu events; returns the last actionable event if any.
    pub fn poll_action(&self) -> Option<TrayAction> {
        let mut action = None;

        while let Ok(event) = TrayIconEvent::receiver().try_recv() {
            if matches!(
                event,
                TrayIconEvent::Click {
                    button: MouseButton::Left,
                    button_state: MouseButtonState::Up,
                    ..
                } | TrayIconEvent::DoubleClick {
                    button: MouseButton::Left,
                    ..
                }
            ) {
                action = Some(TrayAction::Show);
            }
        }

        while let Ok(event) = MenuEvent::receiver().try_recv() {
            if event.id == self.quit_id {
                action = Some(TrayAction::Quit);
            } else if event.id == self.show_id {
                action = Some(TrayAction::Show);
            }
        }

        action
    }
}

fn load_tray_icon() -> Option<Icon> {
    let path = std::path::Path::new(env!("CARGO_MANIFEST_DIR"))
        .join("icons")
        .join("icon.ico");
    let bytes = std::fs::read(&path).ok()?;
    let image = image::load_from_memory(&bytes).ok()?.into_rgba8();
    let (width, height) = image.dimensions();
    Icon::from_rgba(image.into_raw(), width, height).ok()
}
