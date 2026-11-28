use anyhow::Context;
use std::collections::BTreeMap;
use std::fs;
use std::path::{Path, PathBuf};

#[derive(Clone, Debug)]
enum IniLine {
    Raw(String),
    Pair { key: String, value: String },
}

#[derive(Clone, Debug, Default)]
pub struct OptionsIni {
    lines: Vec<IniLine>,
    /// Lowercased key → line index (matches engine case-insensitive lookups).
    indices: BTreeMap<String, usize>,
}

impl OptionsIni {
    pub fn load_from(path: impl AsRef<Path>) -> anyhow::Result<Self> {
        let path = path.as_ref();
        if !path.is_file() {
            return Ok(Self::default());
        }
        let raw = fs::read_to_string(path)
            .with_context(|| format!("failed reading {}", path.display()))?;

        let mut ini = Self::default();
        for line in raw.lines() {
            ini.push_parsed_line(line.to_string());
        }
        Ok(ini)
    }

    pub fn save_to(&self, path: impl AsRef<Path>) -> anyhow::Result<()> {
        let path = path.as_ref();
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent)
                .with_context(|| format!("failed creating {}", parent.display()))?;
        }

        // Match UserPreferences::write: "key = value\n"
        let mut out = String::new();
        for line in &self.lines {
            match line {
                IniLine::Raw(raw) => out.push_str(raw),
                IniLine::Pair { key, value } => {
                    out.push_str(key);
                    out.push_str(" = ");
                    out.push_str(value);
                }
            }
            out.push('\n');
        }

        fs::write(path, out).with_context(|| format!("failed writing {}", path.display()))?;
        Ok(())
    }

    pub fn get_string(&self, key: &str) -> Option<String> {
        let index = self.indices.get(&key.to_ascii_lowercase())?;
        match self.lines.get(*index) {
            Some(IniLine::Pair { value, .. }) => Some(value.trim().to_string()),
            _ => None,
        }
    }

    pub fn set_string(&mut self, key: &str, value: impl Into<String>) {
        let value = value.into();
        let lower = key.to_ascii_lowercase();
        if let Some(index) = self.indices.get(&lower).copied() {
            if let Some(IniLine::Pair { value: slot, .. }) = self.lines.get_mut(index) {
                *slot = value;
                return;
            }
        }
        self.lines.push(IniLine::Pair {
            key: key.to_string(),
            value,
        });
        self.indices.insert(lower, self.lines.len() - 1);
    }

    pub fn get_bool(&self, key: &str) -> Option<bool> {
        let value = self.get_string(key)?;
        // Same lenience as UserPreferences::getBool / isEarlyOptionYes.
        match value.trim().to_ascii_lowercase().as_str() {
            "yes" | "true" | "1" | "on" | "t" | "y" | "ok" => Some(true),
            "no" | "false" | "0" | "off" | "f" | "n" => Some(false),
            _ => None,
        }
    }

    pub fn set_bool(&mut self, key: &str, value: bool) {
        // Game Accept writes lowercase "yes"/"no" for most OptionsMenu keys.
        self.set_string(key, if value { "yes" } else { "no" });
    }

    pub fn get_i32(&self, key: &str) -> Option<i32> {
        self.get_string(key)?.parse::<i32>().ok()
    }

    pub fn set_i32(&mut self, key: &str, value: i32) {
        self.set_string(key, value.to_string());
    }

    #[cfg(test)]
    pub fn has_key(&self, key: &str) -> bool {
        self.indices.contains_key(&key.to_ascii_lowercase())
    }

    pub fn keys_lowercase(&self) -> impl Iterator<Item = &String> {
        self.indices.keys()
    }

    pub fn remove_key(&mut self, key: &str) {
        let lower = key.to_ascii_lowercase();
        let Some(&index) = self.indices.get(&lower) else {
            return;
        };
        self.lines.remove(index);
        self.indices.clear();
        for (i, line) in self.lines.iter().enumerate() {
            if let IniLine::Pair { key, .. } = line {
                self.indices.insert(key.to_ascii_lowercase(), i);
            }
        }
    }

    fn push_parsed_line(&mut self, line: String) {
        let trimmed = line.trim();
        if trimmed.is_empty()
            || trimmed.starts_with(';')
            || trimmed.starts_with('#')
            || trimmed.starts_with('[')
        {
            self.lines.push(IniLine::Raw(line));
            return;
        }

        let Some((raw_key, raw_value)) = line.split_once('=') else {
            self.lines.push(IniLine::Raw(line));
            return;
        };

        let key = raw_key.trim();
        if key.is_empty() {
            self.lines.push(IniLine::Raw(line));
            return;
        }

        let value = raw_value.trim().to_string();
        let index = self.lines.len();
        let lower = key.to_ascii_lowercase();
        self.lines.push(IniLine::Pair {
            key: key.to_string(),
            value,
        });
        // Last duplicate wins, same as findEarlyOptionValueIn / UserPreferences load.
        self.indices.insert(lower, index);
    }
}

/// Same leaf the engine uses under Documents / %LOCALAPPDATA%.
pub const USER_DATA_LEAF: &str = "Command and Conquer Generals Zero Hour Data";

/// Mirror `findUserDataDirectory` in EarlyOptions.h exactly:
/// Documents\{leaf}\ when writable, else %LOCALAPPDATA%\{leaf}\.
pub fn user_data_dir() -> PathBuf {
    if let Ok(forced) = std::env::var("ZH_USER_DATA_DIR") {
        if !forced.trim().is_empty() {
            let path = PathBuf::from(forced.trim_end_matches(['\\', '/']));
            let _ = fs::create_dir_all(&path);
            return path;
        }
    }

    let leaf = USER_DATA_LEAF;
    let documents = dirs::document_dir().map(|d| d.join(leaf));
    let local = dirs::data_local_dir().map(|d| d.join(leaf));

    if let Some(docs) = documents {
        if directory_looks_writable(&docs) {
            return docs;
        }
    }
    if let Some(local_dir) = local {
        let _ = fs::create_dir_all(&local_dir);
        return local_dir;
    }
    dirs::document_dir()
        .unwrap_or_else(|| std::env::current_dir().unwrap_or_else(|_| PathBuf::from(".")))
        .join(leaf)
}

fn directory_looks_writable(dir: &Path) -> bool {
    if fs::create_dir_all(dir).is_err() {
        return false;
    }
    let probe = dir.join("zhr-write-test.tmp");
    match fs::write(&probe, b"ok") {
        Ok(()) => {
            let _ = fs::remove_file(&probe);
            true
        }
        Err(_) => false,
    }
}

pub fn options_ini_path() -> PathBuf {
    user_data_dir().join("Options.ini")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn loads_game_format_and_case_insensitive_keys() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("Options.ini");
        fs::write(
            &path,
            "WindowMode = 2\nStaticGameLOD = Ultra\nUseAlternateMouse = yes\nScrollFactor = 100\n",
        )
        .unwrap();
        let ini = OptionsIni::load_from(&path).unwrap();
        assert_eq!(ini.get_i32("windowmode"), Some(2));
        assert_eq!(ini.get_string("staticgamelod").as_deref(), Some("Ultra"));
        assert_eq!(ini.get_bool("UseAlternateMouse"), Some(true));
        assert_eq!(ini.get_i32("ScrollFactor"), Some(100));
    }

    #[test]
    fn save_matches_userpreferences_spacing() {
        let mut ini = OptionsIni::default();
        ini.set_string("WindowMode", "2");
        ini.set_bool("UseShadowVolumes", true);
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("Options.ini");
        ini.save_to(&path).unwrap();
        let raw = fs::read_to_string(&path).unwrap();
        assert!(raw.contains("WindowMode = 2\n"));
        assert!(raw.contains("UseShadowVolumes = yes\n"));
    }
}
