use serde::{Deserialize, Serialize};
use std::collections::HashMap;
use std::fs;
use std::path::{Path, PathBuf};

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum WindowMode {
    #[default]
    Fullscreen,
    Windowed,
    Borderless,
}

#[derive(Debug, Clone, Default, Serialize, Deserialize)]
pub struct ModSelection {
    pub version: Option<String>,
    pub patches: Vec<String>,
    pub addons: Vec<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct AppConfig {
    pub generals_exe: String,
    pub glm_library: String,
    pub window_mode: WindowMode,
    #[serde(default)]
    pub quick_start: bool,
    pub last_mod: Option<String>,
    pub selections: HashMap<String, ModSelection>,
}

impl Default for AppConfig {
    fn default() -> Self {
        let generals_exe = default_generals_exe();
        Self {
            generals_exe: generals_exe.display().to_string(),
            glm_library: mods_library_path(&generals_exe).display().to_string(),
            window_mode: WindowMode::Fullscreen,
            quick_start: false,
            last_mod: None,
            selections: HashMap::new(),
        }
    }
}

impl AppConfig {
    pub fn load() -> Self {
        let path = config_file_path();
        let Ok(raw) = fs::read_to_string(path) else {
            return Self::default();
        };

        let value: serde_json::Value = match serde_json::from_str(&raw) {
            Ok(v) => v,
            Err(_) => return Self::default(),
        };

        let mut config: AppConfig = match serde_json::from_value(value.clone()) {
            Ok(c) => c,
            Err(_) => return Self::default(),
        };

        if value.get("window_mode").is_none() {
            if value
                .get("windowed")
                .and_then(|v| v.as_bool())
                .unwrap_or(false)
            {
                config.window_mode = WindowMode::Windowed;
            }
        }

        if config.glm_library.trim().is_empty() {
            let exe = Path::new(&config.generals_exe);
            config.glm_library = mods_library_path(exe).display().to_string();
        }

        config
    }

    pub fn save(&self) -> anyhow::Result<()> {
        let path = config_file_path();
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent)?;
        }
        let json = serde_json::to_string_pretty(self)?;
        fs::write(path, json)?;
        Ok(())
    }
}

/// Managed mod library beside the game executable: `<generals.exe parent>/Mods/`.
pub fn mods_library_path(generals_exe: &Path) -> PathBuf {
    let parent = generals_exe.parent().unwrap_or(Path::new("."));
    let mods = parent.join("Mods");
    let _ = fs::create_dir_all(&mods);
    mods
}

pub fn config_file_path() -> PathBuf {
    let mut base = dirs::config_dir().unwrap_or_else(|| PathBuf::from("."));
    base.push("CnCGeneralsZH-Reforged");
    base.push("ModManager");
    base.push("config.json");
    base
}

fn default_generals_exe() -> PathBuf {
    repo_root().join("GeneralsMD").join("Run").join("generals.exe")
}

fn repo_root() -> PathBuf {
    let manifest = Path::new(env!("CARGO_MANIFEST_DIR"));
    manifest
        .parent()
        .and_then(|p| p.parent())
        .map(Path::to_path_buf)
        .unwrap_or_else(|| manifest.to_path_buf())
}