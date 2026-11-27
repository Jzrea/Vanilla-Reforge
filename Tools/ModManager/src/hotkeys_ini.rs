use anyhow::Context;
use std::collections::BTreeMap;
use std::fs;
use std::path::{Path, PathBuf};

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct HotkeyCommand {
    pub key: String,
    pub modifiers: String,
    pub useable_in: String,
}

impl HotkeyCommand {
    fn none() -> Self {
        Self {
            key: "KEY_NONE".to_string(),
            modifiers: "NONE".to_string(),
            useable_in: "NONE".to_string(),
        }
    }
}

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct HotkeysIni {
    pub fixed_order_keys: bool,
    pub command_bar_grid: bool,
    pub commands: BTreeMap<String, HotkeyCommand>,
    pub buttons: BTreeMap<String, String>,
}

impl HotkeysIni {
    pub fn load_from(path: impl AsRef<Path>) -> anyhow::Result<Self> {
        let path = path.as_ref();
        if !path.is_file() {
            return Ok(Self::default());
        }
        let text = fs::read_to_string(path)
            .with_context(|| format!("failed reading {}", path.display()))?;
        Ok(Self::parse(&text))
    }

    pub fn save_to(&self, path: impl AsRef<Path>) -> anyhow::Result<()> {
        let path = path.as_ref();
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent)
                .with_context(|| format!("failed creating {}", parent.display()))?;
        }
        fs::write(path, self.format())
            .with_context(|| format!("failed writing {}", path.display()))?;
        Ok(())
    }

    pub fn parse(text: &str) -> Self {
        let mut out = Self {
            fixed_order_keys: true,
            command_bar_grid: false,
            ..Self::default()
        };

        let lines = text.replace("\r\n", "\n");
        let mut i = 0usize;
        let all: Vec<&str> = lines.lines().collect();
        while i < all.len() {
            let line = all[i].trim();
            if line.is_empty() || line.starts_with(';') || line.starts_with('#') {
                i += 1;
                continue;
            }

            let (block_type, block_name) = parse_header(line);
            if block_type.is_empty() {
                i += 1;
                continue;
            }

            i += 1;
            let mut fields = BTreeMap::<String, String>::new();
            while i < all.len() {
                let l = all[i].trim();
                if l.eq_ignore_ascii_case("End") {
                    i += 1;
                    break;
                }
                if let Some((k, v)) = l.split_once('=') {
                    fields.insert(k.trim().to_string(), v.trim().to_string());
                }
                i += 1;
            }

            match block_type {
                "FixedOrderKeys" => {
                    out.fixed_order_keys = !matches!(
                        lowered(fields.get("Enabled")),
                        Some("no") | Some("false")
                    );
                }
                "CommandBarGrid" => {
                    out.command_bar_grid = matches!(lowered(fields.get("Enabled")), Some("yes"));
                }
                "CommandMap" => {
                    if !block_name.starts_with("END_") {
                        let key = fields
                            .get("Key")
                            .cloned()
                            .unwrap_or_else(|| "KEY_NONE".to_string());
                        let modifiers = fields
                            .get("Modifiers")
                            .cloned()
                            .unwrap_or_else(|| "NONE".to_string());
                        let useable_in = fields
                            .get("UseableIn")
                            .cloned()
                            .unwrap_or_else(|| "GAME".to_string());
                        out.commands.insert(
                            block_name.to_string(),
                            HotkeyCommand {
                                key,
                                modifiers,
                                useable_in,
                            },
                        );
                    }
                }
                "CommandButtonHotKey" => {
                    let key = fields.get("Key").cloned().unwrap_or_else(|| "NONE".to_string());
                    out.buttons.insert(block_name.to_string(), key);
                }
                _ => {}
            }
        }

        out
    }

    pub fn format(&self) -> String {
        let mut out = String::new();
        out.push_str(
            "; Zero Hour Reforged hotkeys, written by ModManager.\r\n\
             ; Only overrides are written.\r\n\r\n",
        );

        if !self.fixed_order_keys {
            out.push_str("FixedOrderKeys\r\n  Enabled = No\r\nEnd\r\n\r\n");
        }
        if self.command_bar_grid {
            out.push_str("CommandBarGrid\r\n  Enabled = Yes\r\nEnd\r\n\r\n");
        }

        for (name, command) in &self.commands {
            out.push_str(&format!("CommandMap {name}\r\n"));
            out.push_str(&format!("  Key = {}\r\n", command.key));
            out.push_str("  Transition = DOWN\r\n");
            out.push_str(&format!("  Modifiers = {}\r\n", command.modifiers));
            out.push_str(&format!("  UseableIn = {}\r\n", command.useable_in));
            out.push_str("End\r\n\r\n");
        }

        for (name, key) in &self.buttons {
            out.push_str(&format!("CommandButtonHotKey {name}\r\n"));
            out.push_str(&format!("  Key = {key}\r\n"));
            out.push_str("End\r\n\r\n");
        }

        out
    }

    pub fn set_command(&mut self, id: &str, key: &str) {
        if key.eq_ignore_ascii_case("NONE") {
            self.commands.insert(id.to_string(), HotkeyCommand::none());
            return;
        }
        self.commands.insert(
            id.to_string(),
            HotkeyCommand {
                key: normalize_map_key(key),
                modifiers: "NONE".to_string(),
                useable_in: "GAME".to_string(),
            },
        );
    }

    pub fn set_button(&mut self, id: &str, key: &str) {
        self.buttons
            .insert(id.to_string(), normalize_button_key(key).to_string());
    }
}

fn parse_header(line: &str) -> (&str, &str) {
    if let Some(rest) = line.strip_prefix("CommandMap ") {
        return ("CommandMap", rest.trim());
    }
    if let Some(rest) = line.strip_prefix("CommandButtonHotKey ") {
        return ("CommandButtonHotKey", rest.trim());
    }
    if line.eq_ignore_ascii_case("FixedOrderKeys") {
        return ("FixedOrderKeys", "");
    }
    if line.eq_ignore_ascii_case("CommandBarGrid") {
        return ("CommandBarGrid", "");
    }
    ("", "")
}

fn lowered(value: Option<&String>) -> Option<&str> {
    value.map(|v| v.trim()).map(|v| {
        if v.eq_ignore_ascii_case("yes") {
            "yes"
        } else if v.eq_ignore_ascii_case("no") {
            "no"
        } else if v.eq_ignore_ascii_case("false") {
            "false"
        } else {
            v
        }
    })
}

fn normalize_map_key(key: &str) -> String {
    let key = key.trim().to_uppercase();
    if key == "NONE" || key == "KEY_NONE" {
        "KEY_NONE".to_string()
    } else if key.starts_with("KEY_") {
        key
    } else {
        format!("KEY_{key}")
    }
}

fn normalize_button_key(key: &str) -> &str {
    let key = key.trim();
    if key.is_empty() || key.eq_ignore_ascii_case("NONE") {
        "NONE"
    } else {
        key
    }
}

pub fn hotkeys_ini_path() -> PathBuf {
    let base = dirs::document_dir()
        .unwrap_or_else(|| std::env::current_dir().unwrap_or_else(|_| PathBuf::from(".")));
    base.join("Command and Conquer Generals Zero Hour Data")
        .join("Hotkeys.ini")
}

pub const DEFAULT_COMMAND_IDS: &[&str] = &[
    "SELECT_NEXT_IDLE_WORKER",
    "SELECT_ALL_MILITARY",
    "SELECT_MATCHING_UNITS",
    "VIEW_COMMAND_CENTER",
    "VIEW_LAST_RADAR_EVENT",
    "SCATTER",
    "STOP",
    "GUARD",
    "ATTACK_MOVE",
    "WAYPOINTS",
    "PREFER_SELECTION",
    "SELECT_TEAM1",
    "SELECT_TEAM2",
    "SELECT_TEAM3",
    "SELECT_TEAM4",
    "TAKE_SCREENSHOT",
    "SIGNAL_ATTACK",
    "SIGNAL_DEFEND",
    "SIGNAL_ATTENTION",
];

pub const DEFAULT_BUTTON_IDS: &[&str] = &[
    "Command_Sell",
    "Command_Stop",
    "Command_Guard",
    "Command_ForceAttack",
    "Command_ExitContainer",
    "Command_ConstructAmericaBarracks",
];

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parse_and_format_round_trip() {
        let source = "FixedOrderKeys\r\n  Enabled = No\r\nEnd\r\n\r\n\
                      CommandMap SELECT_TEAM1\r\n  Key = KEY_1\r\n  Transition = DOWN\r\n  Modifiers = NONE\r\n  UseableIn = GAME\r\nEnd\r\n\r\n\
                      CommandButtonHotKey Command_Sell\r\n  Key = S\r\nEnd\r\n\r\n";
        let parsed = HotkeysIni::parse(source);
        let formatted = parsed.format();
        let reparsed = HotkeysIni::parse(&formatted);
        assert_eq!(parsed, reparsed);
    }
}
