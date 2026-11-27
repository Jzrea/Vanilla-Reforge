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

        let mut out = String::new();
        for line in &self.lines {
            match line {
                IniLine::Raw(raw) => out.push_str(raw),
                IniLine::Pair { key, value } => {
                    out.push_str(key);
                    out.push('=');
                    out.push_str(value);
                }
            }
            out.push('\n');
        }

        fs::write(path, out).with_context(|| format!("failed writing {}", path.display()))?;
        Ok(())
    }

    pub fn get_string(&self, key: &str) -> Option<String> {
        let index = self.indices.get(key)?;
        match self.lines.get(*index) {
            Some(IniLine::Pair { value, .. }) => Some(value.trim().to_string()),
            _ => None,
        }
    }

    pub fn set_string(&mut self, key: &str, value: impl Into<String>) {
        let value = value.into();
        if let Some(index) = self.indices.get(key).copied() {
            if let Some(IniLine::Pair { value: slot, .. }) = self.lines.get_mut(index) {
                *slot = value;
                return;
            }
        }
        self.lines.push(IniLine::Pair {
            key: key.to_string(),
            value,
        });
        self.indices.insert(key.to_string(), self.lines.len() - 1);
    }

    pub fn get_bool(&self, key: &str) -> Option<bool> {
        let value = self.get_string(key)?;
        match value.trim().to_ascii_lowercase().as_str() {
            "yes" | "true" | "1" | "on" => Some(true),
            "no" | "false" | "0" | "off" => Some(false),
            _ => None,
        }
    }

    pub fn set_bool(&mut self, key: &str, value: bool) {
        self.set_string(key, if value { "Yes" } else { "No" });
    }

    pub fn get_i32(&self, key: &str) -> Option<i32> {
        self.get_string(key)?.parse::<i32>().ok()
    }

    pub fn set_i32(&mut self, key: &str, value: i32) {
        self.set_string(key, value.to_string());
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
        self.lines.push(IniLine::Pair {
            key: key.to_string(),
            value,
        });
        self.indices.insert(key.to_string(), index);
    }
}

pub fn options_ini_path() -> PathBuf {
    let base = dirs::document_dir()
        .unwrap_or_else(|| std::env::current_dir().unwrap_or_else(|_| PathBuf::from(".")));
    base.join("Command and Conquer Generals Zero Hour Data")
        .join("Options.ini")
}
