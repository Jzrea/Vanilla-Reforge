use serde::{Deserialize, Serialize};
use std::collections::HashMap;
use std::fs;
use std::path::{Path, PathBuf};

const APP_CONFIG_ROOT: &str = "CnCGeneralsZH-Reforged";
const CONFIG_FOLDER: &str = "GameLauncher";
const LEGACY_CONFIG_FOLDER: &str = "ModManager";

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
        migrate_legacy_config_if_needed(&path, &legacy_config_file_path());
        let Ok(raw) = fs::read_to_string(&path) else {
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
    config_file_under(dirs::config_dir().unwrap_or_else(|| PathBuf::from(".")), CONFIG_FOLDER)
}

fn legacy_config_file_path() -> PathBuf {
    config_file_under(
        dirs::config_dir().unwrap_or_else(|| PathBuf::from(".")),
        LEGACY_CONFIG_FOLDER,
    )
}

fn config_file_under(config_root: PathBuf, app_folder: &str) -> PathBuf {
    let mut base = config_root;
    base.push(APP_CONFIG_ROOT);
    base.push(app_folder);
    base.push("config.json");
    base
}

/// If the new config is missing and a legacy ModManager config exists, copy it
/// into the GameLauncher path. Leaves the legacy file in place as a backup.
fn migrate_legacy_config_if_needed(new_path: &Path, legacy_path: &Path) {
    if new_path.exists() {
        return;
    }
    if !legacy_path.is_file() {
        return;
    }
    if let Some(parent) = new_path.parent() {
        let _ = fs::create_dir_all(parent);
    }
    let _ = fs::copy(legacy_path, new_path);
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

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Write;

    fn write_config(path: &Path, body: &str) {
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent).unwrap();
        }
        let mut file = fs::File::create(path).unwrap();
        file.write_all(body.as_bytes()).unwrap();
    }

    #[test]
    fn config_paths_use_game_launcher_folder() {
        let root = PathBuf::from("fake-config");
        let path = config_file_under(root, CONFIG_FOLDER);
        assert_eq!(
            path.file_name().and_then(|s| s.to_str()),
            Some("config.json")
        );
        let parts: Vec<_> = path
            .components()
            .filter_map(|c| c.as_os_str().to_str().map(str::to_string))
            .collect();
        assert!(parts.iter().any(|p| p == APP_CONFIG_ROOT));
        assert!(parts.iter().any(|p| p == CONFIG_FOLDER));
    }

    #[test]
    fn migrate_noop_when_new_config_exists() {
        let dir = tempfile::tempdir().unwrap();
        let new_path = dir.path().join("GameLauncher").join("config.json");
        let legacy_path = dir.path().join("ModManager").join("config.json");
        write_config(&new_path, r#"{"source":"new"}"#);
        write_config(&legacy_path, r#"{"source":"legacy"}"#);

        migrate_legacy_config_if_needed(&new_path, &legacy_path);

        let raw = fs::read_to_string(&new_path).unwrap();
        assert!(raw.contains("new"));
        assert!(!raw.contains("legacy"));
        assert!(legacy_path.is_file());
    }

    #[test]
    fn migrate_copies_legacy_when_new_missing() {
        let dir = tempfile::tempdir().unwrap();
        let new_path = dir.path().join("GameLauncher").join("config.json");
        let legacy_path = dir.path().join("ModManager").join("config.json");
        write_config(&legacy_path, r#"{"source":"legacy"}"#);

        migrate_legacy_config_if_needed(&new_path, &legacy_path);

        assert!(new_path.is_file());
        let raw = fs::read_to_string(&new_path).unwrap();
        assert!(raw.contains("legacy"));
        assert!(legacy_path.is_file());
    }

    #[test]
    fn migrate_noop_when_neither_exists() {
        let dir = tempfile::tempdir().unwrap();
        let new_path = dir.path().join("GameLauncher").join("config.json");
        let legacy_path = dir.path().join("ModManager").join("config.json");

        migrate_legacy_config_if_needed(&new_path, &legacy_path);

        assert!(!new_path.exists());
        assert!(!legacy_path.exists());
    }
}
