//! Hotkeys.ini in the engine's launcher/options format (`HotKey.cpp` Hotkeys_*).

use anyhow::Context;
use std::collections::BTreeMap;
use std::fs;
use std::path::{Path, PathBuf};

pub const HOTKEYS_LAUNCHER_PART: &str = "; the launcher's own keys from here on";

pub const HOTKEY_KEY_NAMES: &[&str] = &[
    "KEY_ESC",
    "KEY_BACKSPACE",
    "KEY_ENTER",
    "KEY_SPACE",
    "KEY_TAB",
    "KEY_F1",
    "KEY_F2",
    "KEY_F3",
    "KEY_F4",
    "KEY_F5",
    "KEY_F6",
    "KEY_F7",
    "KEY_F8",
    "KEY_F9",
    "KEY_F10",
    "KEY_F11",
    "KEY_F12",
    "KEY_A",
    "KEY_B",
    "KEY_C",
    "KEY_D",
    "KEY_E",
    "KEY_F",
    "KEY_G",
    "KEY_H",
    "KEY_I",
    "KEY_J",
    "KEY_K",
    "KEY_L",
    "KEY_M",
    "KEY_N",
    "KEY_O",
    "KEY_P",
    "KEY_Q",
    "KEY_R",
    "KEY_S",
    "KEY_T",
    "KEY_U",
    "KEY_V",
    "KEY_W",
    "KEY_X",
    "KEY_Y",
    "KEY_Z",
    "KEY_1",
    "KEY_2",
    "KEY_3",
    "KEY_4",
    "KEY_5",
    "KEY_6",
    "KEY_7",
    "KEY_8",
    "KEY_9",
    "KEY_0",
    "KEY_KP1",
    "KEY_KP2",
    "KEY_KP3",
    "KEY_KP4",
    "KEY_KP5",
    "KEY_KP6",
    "KEY_KP7",
    "KEY_KP8",
    "KEY_KP9",
    "KEY_KP0",
    "KEY_KPPLUS",
    "KEY_KPMINUS",
    "KEY_KPSLASH",
    "KEY_MINUS",
    "KEY_EQUAL",
    "KEY_LBRACKET",
    "KEY_RBRACKET",
    "KEY_SEMICOLON",
    "KEY_APOSTROPHE",
    "KEY_TICK",
    "KEY_BACKSLASH",
    "KEY_COMMA",
    "KEY_PERIOD",
    "KEY_SLASH",
    "KEY_UP",
    "KEY_DOWN",
    "KEY_LEFT",
    "KEY_RIGHT",
    "KEY_HOME",
    "KEY_END",
    "KEY_PGUP",
    "KEY_PGDN",
    "KEY_INS",
    "KEY_DEL",
];

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct HotkeyBinding {
    /// KEY_ name, empty for no key.
    pub key: String,
    pub modifiers: String,
}

impl HotkeyBinding {
    pub fn none() -> Self {
        Self {
            key: String::new(),
            modifiers: "NONE".to_string(),
        }
    }

    pub fn new(key: impl Into<String>, modifiers: impl Into<String>) -> Self {
        Self {
            key: key.into(),
            modifiers: modifiers.into(),
        }
    }

    pub fn is_empty(&self) -> bool {
        self.key.is_empty() && self.modifiers == "NONE"
    }
}

impl Default for HotkeyBinding {
    fn default() -> Self {
        Self::none()
    }
}

/// Minimal row metadata needed to format/parse overrides (pairs, usableIn, defaults).
#[derive(Clone, Debug)]
pub struct FormatRow {
    pub id: String,
    pub binding: HotkeyBinding,
    pub usable_in: String,
    pub pair: String,
    pub bar_only: bool,
    pub launcher_default: bool,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct HotkeysIni {
    pub fixed_order_keys: bool,
    pub command_bar_grid: bool,
    pub commands: BTreeMap<String, HotkeyBinding>,
    pub buttons: BTreeMap<String, String>,
    /// Text after `HOTKEYS_LAUNCHER_PART` (may start with newline).
    pub launcher_part: String,
    /// CommandMap blocks from `launcher_part` (`Hotkeys_launcherKeys`).
    pub launcher_commands: BTreeMap<String, HotkeyBinding>,
    /// CommandButtonHotKey blocks from `launcher_part`.
    pub launcher_buttons: BTreeMap<String, String>,
}

impl Default for HotkeysIni {
    fn default() -> Self {
        Self::default_file()
    }
}

impl HotkeysIni {
    pub fn load_from(path: impl AsRef<Path>, rows: &[FormatRow]) -> anyhow::Result<Self> {
        let path = path.as_ref();
        if !path.is_file() {
            return Ok(Self::default_file());
        }
        let text = fs::read_to_string(path)
            .with_context(|| format!("failed reading {}", path.display()))?;
        Ok(Self::parse(&text, rows))
    }

    pub fn save_to(&self, path: impl AsRef<Path>, rows: &[FormatRow]) -> anyhow::Result<()> {
        let path = path.as_ref();
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent)
                .with_context(|| format!("failed creating {}", parent.display()))?;
        }
        fs::write(path, self.format(rows))
            .with_context(|| format!("failed writing {}", path.display()))?;
        Ok(())
    }

    pub fn default_file() -> Self {
        Self {
            fixed_order_keys: true,
            command_bar_grid: false,
            commands: BTreeMap::new(),
            buttons: BTreeMap::new(),
            launcher_part: String::new(),
            launcher_commands: BTreeMap::new(),
            launcher_buttons: BTreeMap::new(),
        }
    }

    pub fn parse(text: &str, rows: &[FormatRow]) -> Self {
        let mut out = Self::default_file();
        let part_at = text.find(HOTKEYS_LAUNCHER_PART);
        if let Some(at) = part_at {
            out.launcher_part = text[at + HOTKEYS_LAUNCHER_PART.len()..].to_string();
        }
        let player = match part_at {
            Some(at) => &text[..at],
            None => text,
        };

        for block in ini_blocks(player) {
            let key = block.field("Key", "");
            match block.block_type.as_str() {
                "FixedOrderKeys" => {
                    let enabled = lowered(&block.field("Enabled", "yes"));
                    out.fixed_order_keys = !(enabled == "no" || enabled == "false");
                }
                "CommandBarGrid" => {
                    out.command_bar_grid = lowered(&block.field("Enabled", "no")) == "yes";
                }
                "CommandButtonHotKey" => {
                    let letter = key.len() == 1 && key.chars().next().is_some_and(|c| c.is_ascii_alphanumeric());
                    out.buttons.insert(
                        block.name.clone(),
                        if letter {
                            key.to_uppercase()
                        } else {
                            String::new()
                        },
                    );
                }
                "CommandMap" if !block.name.starts_with("END_") => {
                    out.commands
                        .insert(block.name.clone(), command_map_binding(&block, &key));
                }
                _ => {}
            }
        }

        // Same as Hotkeys_launcherKeys: the file's trailer is the launcher's moves, not the player's.
        for block in ini_blocks(&out.launcher_part) {
            let key = block.field("Key", "");
            if block.block_type == "CommandButtonHotKey" {
                let letter =
                    key.len() == 1 && key.chars().next().is_some_and(|c| c.is_ascii_alphanumeric());
                out.launcher_buttons.insert(
                    block.name.clone(),
                    if letter {
                        key.to_uppercase()
                    } else {
                        String::new()
                    },
                );
            } else if block.block_type == "CommandMap" && !block.name.starts_with("END_") {
                out.launcher_commands
                    .insert(block.name.clone(), command_map_binding(&block, &key));
            }
        }

        // Launcher defaults written for the game are not player changes.
        for row in rows {
            if !row.bar_only && !row.launcher_default {
                continue;
            }
            if let Some(binding) = out.commands.get(&row.id) {
                if binding == &row.binding {
                    out.commands.remove(&row.id);
                }
            }
        }
        out
    }

    pub fn format(&self, rows: &[FormatRow]) -> String {
        let mut out = String::from(
            "; Zero Hour Reforged hotkeys, written by Game Launcher. Only what differs from the\r\n\
             ; game is here. The game reads it at start; it is not part of the multiplayer checksum.\r\n\
             \r\n",
        );
        if !self.fixed_order_keys {
            out.push_str("FixedOrderKeys\r\n  Enabled = No\r\nEnd\r\n\r\n");
        }
        if self.command_bar_grid {
            out.push_str("CommandBarGrid\r\n  Enabled = Yes\r\nEnd\r\n\r\n");
        }

        let mut named: BTreeMap<String, bool> = BTreeMap::new();
        let mut ids: Vec<&String> = self.commands.keys().collect();
        ids.sort_by(|a, b| {
            if name_less(a, b) {
                std::cmp::Ordering::Less
            } else if name_less(b, a) {
                std::cmp::Ordering::Greater
            } else {
                std::cmp::Ordering::Equal
            }
        });

        for id in ids {
            let binding = self.commands.get(id).expect("key present");
            let row = rows.iter().find(|r| r.id == *id);
            let chord = !binding.key.is_empty() || binding.modifiers != "NONE";
            for half in 0..2 {
                if half == 1 && row.map(|r| r.pair.is_empty()).unwrap_or(true) {
                    break;
                }
                let name = if half == 0 {
                    id.as_str()
                } else {
                    row.map(|r| r.pair.as_str()).unwrap_or("")
                };
                named.insert(name.to_string(), true);
                out.push_str(&format!("CommandMap {name}\r\n"));
                out.push_str(&format!(
                    "  Key = {}\r\n",
                    if binding.key.is_empty() {
                        "KEY_NONE"
                    } else {
                        binding.key.as_str()
                    }
                ));
                out.push_str(&format!(
                    "  Transition = {}\r\n",
                    if half == 0 { "DOWN" } else { "UP" }
                ));
                out.push_str(&format!(
                    "  Modifiers = {}\r\n",
                    if chord {
                        binding.modifiers.as_str()
                    } else {
                        "NONE"
                    }
                ));
                let usable = if chord {
                    row.map(|r| r.usable_in.as_str()).unwrap_or("GAME")
                } else {
                    "NONE"
                };
                out.push_str(&format!("  UseableIn = {usable}\r\n"));
                out.push_str("End\r\n\r\n");
            }
        }

        let mut buttons: Vec<&String> = self.buttons.keys().collect();
        buttons.sort_by(|a, b| {
            if name_less(a, b) {
                std::cmp::Ordering::Less
            } else if name_less(b, a) {
                std::cmp::Ordering::Greater
            } else {
                std::cmp::Ordering::Equal
            }
        });
        for name in buttons {
            let key = self.buttons.get(name).expect("key present");
            named.insert(name.clone(), true);
            out.push_str(&format!("CommandButtonHotKey {name}\r\n"));
            out.push_str(&format!(
                "  Key = {}\r\n",
                if key.is_empty() { "NONE" } else { key.as_str() }
            ));
            out.push_str("End\r\n\r\n");
        }

        out.push_str(HOTKEYS_LAUNCHER_PART);
        out.push_str(&launcher_part_without(&self.launcher_part, &named));
        out
    }

    pub fn set_command_binding(&mut self, id: &str, binding: HotkeyBinding) {
        self.commands.insert(id.to_string(), binding);
    }

    pub fn clear_command(&mut self, id: &str) {
        self.commands.remove(id);
    }

    pub fn set_button_letter(&mut self, id: &str, letter: &str) {
        let letter = letter.trim();
        if letter.is_empty() || letter.eq_ignore_ascii_case("NONE") {
            self.buttons.insert(id.to_string(), String::new());
        } else {
            let c = letter.chars().next().unwrap_or('?');
            self.buttons
                .insert(id.to_string(), c.to_ascii_uppercase().to_string());
        }
    }

    pub fn clear_button(&mut self, id: &str) {
        self.buttons.remove(id);
    }
}

pub fn is_key_name(key: &str) -> bool {
    HOTKEY_KEY_NAMES.iter().any(|k| *k == key)
}

pub fn can_clash(one: &str, other: &str) -> bool {
    one.starts_with("OBSERVER_") == other.starts_with("OBSERVER_")
}

/// English words for a binding (`Hotkeys_chordText`).
pub fn chord_text(binding: &HotkeyBinding) -> String {
    let mut text = String::new();
    let mods = binding.modifiers.as_str();
    if matches!(
        mods,
        "CTRL" | "CTRL_ALT" | "SHIFT_CTRL" | "SHIFT_ALT_CTRL"
    ) {
        text = "Ctrl".to_string();
    }
    if matches!(
        mods,
        "ALT" | "CTRL_ALT" | "SHIFT_ALT" | "SHIFT_ALT_CTRL"
    ) {
        if text.is_empty() {
            text = "Alt".to_string();
        } else {
            text.push_str(" + Alt");
        }
    }
    if matches!(
        mods,
        "SHIFT" | "SHIFT_CTRL" | "SHIFT_ALT" | "SHIFT_ALT_CTRL"
    ) {
        if text.is_empty() {
            text = "Shift".to_string();
        } else {
            text.push_str(" + Shift");
        }
    }
    if binding.key.is_empty() {
        return text;
    }
    let name = binding
        .key
        .strip_prefix("KEY_")
        .unwrap_or(binding.key.as_str());
    let words: &[(&str, &str)] = &[
        ("ESC", "Esc"),
        ("BACKSPACE", "Backspace"),
        ("ENTER", "Enter"),
        ("SPACE", "Space"),
        ("TAB", "Tab"),
        ("LBRACKET", "["),
        ("RBRACKET", "]"),
        ("SEMICOLON", ";"),
        ("APOSTROPHE", "'"),
        ("TICK", "`"),
        ("BACKSLASH", "\\"),
        ("COMMA", ","),
        ("PERIOD", "."),
        ("SLASH", "/"),
        ("MINUS", "-"),
        ("EQUAL", "="),
        ("UP", "Up"),
        ("DOWN", "Down"),
        ("LEFT", "Left"),
        ("RIGHT", "Right"),
        ("HOME", "Home"),
        ("END", "End"),
        ("PGUP", "Page Up"),
        ("PGDN", "Page Down"),
        ("INS", "Insert"),
        ("DEL", "Delete"),
        ("KPPLUS", "Num +"),
        ("KPMINUS", "Num -"),
        ("KPSLASH", "Num /"),
    ];
    let mut word = name.to_string();
    for (from, to) in words {
        if name == *from {
            word = (*to).to_string();
            break;
        }
    }
    if name.len() == 3 && name.starts_with("KP") && name.as_bytes()[2].is_ascii_digit() {
        word = format!("Num {}", name.chars().nth(2).unwrap());
    }
    if text.is_empty() {
        word
    } else {
        format!("{text} + {word}")
    }
}

pub fn modifier_name(ctrl: bool, alt: bool, shift: bool) -> &'static str {
    const NAMES: [&str; 8] = [
        "NONE",
        "CTRL",
        "ALT",
        "CTRL_ALT",
        "SHIFT",
        "SHIFT_CTRL",
        "SHIFT_ALT",
        "SHIFT_ALT_CTRL",
    ];
    NAMES[(usize::from(ctrl)) | (usize::from(alt) << 1) | (usize::from(shift) << 2)]
}

pub fn name_less(left: &str, right: &str) -> bool {
    let common = left.len().min(right.len());
    for at in 0..common {
        let l = collation_weight(left.as_bytes()[at]);
        let r = collation_weight(right.as_bytes()[at]);
        if l != r {
            return l < r;
        }
    }
    if left.len() != right.len() {
        return left.len() < right.len();
    }
    for at in 0..common {
        if left.as_bytes()[at] != right.as_bytes()[at] {
            return left.as_bytes()[at].is_ascii_lowercase();
        }
    }
    false
}

fn collation_weight(c: u8) -> i32 {
    const PUNCTUATION: &[u8] = b"_-,;:!?.'\"()[]{}@*/\\&#%`^+<=>|~$";
    if c.is_ascii_whitespace() {
        return 1;
    }
    if let Some(at) = PUNCTUATION.iter().position(|&p| p == c) {
        return 10 + at as i32;
    }
    if c.is_ascii_digit() {
        return 100 + (c - b'0') as i32;
    }
    if c.is_ascii_alphabetic() {
        return 200 + (c.to_ascii_lowercase() - b'a') as i32;
    }
    300 + c as i32
}

fn launcher_part_without(part: &str, names: &BTreeMap<String, bool>) -> String {
    if part.is_empty() {
        return "\r\n".to_string();
    }
    let normalized = part.replace("\r\n", "\n");
    let lines: Vec<&str> = normalized.split('\n').collect();
    let mut kept: Vec<&str> = Vec::new();
    let mut each = 0usize;
    while each < lines.len() {
        let line = lines[each].trim();
        let header = line.starts_with("CommandMap ") || line.starts_with("CommandButtonHotKey ");
        if header {
            let name = line
                .split_once(' ')
                .map(|(_, n)| n.trim())
                .unwrap_or("")
                .to_string();
            if names.contains_key(&name) {
                while each < lines.len() && lowered(lines[each].trim()) != "end" {
                    each += 1;
                }
                if each + 1 < lines.len() && lines[each + 1].trim().is_empty() {
                    each += 1;
                }
                each += 1;
                continue;
            }
        }
        kept.push(lines[each]);
        each += 1;
    }
    let mut out = String::new();
    for (i, line) in kept.iter().enumerate() {
        if i > 0 {
            out.push_str("\r\n");
        }
        out.push_str(line);
    }
    out
}

struct IniBlock {
    block_type: String,
    name: String,
    fields: Vec<(String, String)>,
}

impl IniBlock {
    fn field(&self, key: &str, otherwise: &str) -> String {
        let want = lowered(key);
        for (k, v) in &self.fields {
            if lowered(k) == want {
                return v.clone();
            }
        }
        otherwise.to_string()
    }
}

fn command_map_binding(block: &IniBlock, key: &str) -> HotkeyBinding {
    let usable_in = block.field("UseableIn", "");
    let modifiers = block.field("Modifiers", "NONE");
    let none = lowered(&usable_in) == "none";
    let named = is_key_name(key);
    let mods_only = lowered(key) == "key_none" && !none && modifiers != "NONE";
    if none || (!named && !mods_only) {
        HotkeyBinding::none()
    } else if named {
        HotkeyBinding::new(key, modifiers)
    } else {
        HotkeyBinding::new(String::new(), modifiers)
    }
}

fn ini_blocks(text: &str) -> Vec<IniBlock> {
    let mut blocks = Vec::new();
    let mut open = false;
    let mut depth = 0i32;
    let mut block = IniBlock {
        block_type: String::new(),
        name: String::new(),
        fields: Vec::new(),
    };
    for raw in text.replace("\r\n", "\n").split('\n') {
        let mut line = raw.to_string();
        if let Some(at) = line.find(';') {
            line.truncate(at);
        }
        if let Some(at) = line.find("//") {
            line.truncate(at);
        }
        let line = line.trim();
        if line.is_empty() {
            continue;
        }
        let word_end = line.find(|c: char| c == ' ' || c == '\t' || c == '=').unwrap_or(line.len());
        let word = &line[..word_end];
        if !open {
            block = IniBlock {
                block_type: word.to_string(),
                name: {
                    let rest = line[word.len()..].trim();
                    let name_end = rest
                        .find(|c: char| c == ' ' || c == '\t')
                        .unwrap_or(rest.len());
                    rest[..name_end].to_string()
                },
                fields: Vec::new(),
            };
            open = true;
            depth = 0;
            continue;
        }
        if lowered(word) == "end" {
            if depth == 0 {
                blocks.push(block);
                block = IniBlock {
                    block_type: String::new(),
                    name: String::new(),
                    fields: Vec::new(),
                };
                open = false;
            } else {
                depth -= 1;
            }
        } else if !line.chars().any(|c| c == ' ' || c == '\t' || c == '=') {
            depth += 1;
        } else if depth == 0 {
            if let Some(eq) = line.find('=') {
                block.fields.push((
                    line[..eq].trim().to_string(),
                    line[eq + 1..].trim().to_string(),
                ));
            } else {
                block.fields.push((
                    word.to_string(),
                    line[word.len()..].trim().to_string(),
                ));
            }
        }
    }
    blocks
}

fn lowered(s: &str) -> String {
    s.to_ascii_lowercase()
}

pub fn hotkeys_ini_path_for(file_name: &str) -> PathBuf {
    crate::options_ini::user_data_dir().join(file_name)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sample_rows() -> Vec<FormatRow> {
        vec![
            FormatRow {
                id: "SELECT_TEAM1".into(),
                binding: HotkeyBinding::new("KEY_1", "NONE"),
                usable_in: "GAME".into(),
                pair: String::new(),
                bar_only: false,
                launcher_default: false,
            },
            FormatRow {
                id: "BEGIN_CAMERA_ROTATE_LEFT".into(),
                binding: HotkeyBinding::new("KEY_KP4", "NONE"),
                usable_in: "GAME".into(),
                pair: "END_CAMERA_ROTATE_LEFT".into(),
                bar_only: false,
                launcher_default: false,
            },
            FormatRow {
                id: "SELECT_NEXT_IDLE_WORKER".into(),
                binding: HotkeyBinding::new("KEY_I", "NONE"),
                usable_in: "GAME".into(),
                pair: String::new(),
                bar_only: false,
                launcher_default: true,
            },
            FormatRow {
                id: "BEGIN_FORCEATTACK".into(),
                binding: HotkeyBinding::new("", "CTRL"),
                usable_in: "GAME".into(),
                pair: "END_FORCEATTACK".into(),
                bar_only: true,
                launcher_default: false,
            },
        ]
    }

    #[test]
    fn modifiers_and_pairs_round_trip() {
        let rows = sample_rows();
        let mut file = HotkeysIni::default_file();
        file.commands.insert(
            "SELECT_TEAM1".into(),
            HotkeyBinding::new("KEY_Q", "CTRL"),
        );
        file.commands.insert(
            "BEGIN_CAMERA_ROTATE_LEFT".into(),
            HotkeyBinding::new("KEY_LBRACKET", "NONE"),
        );
        let formatted = file.format(&rows);
        assert!(formatted.contains("Modifiers = CTRL"));
        assert!(formatted.contains("CommandMap END_CAMERA_ROTATE_LEFT"));
        assert!(formatted.contains("Transition = UP"));
        assert!(formatted.contains(HOTKEYS_LAUNCHER_PART));
        let parsed = HotkeysIni::parse(&formatted, &rows);
        assert_eq!(
            parsed.commands.get("SELECT_TEAM1").unwrap().modifiers,
            "CTRL"
        );
        assert_eq!(
            parsed.commands.get("BEGIN_CAMERA_ROTATE_LEFT").unwrap().key,
            "KEY_LBRACKET"
        );
    }

    #[test]
    fn launcher_part_preserved_and_stripped() {
        let rows = sample_rows();
        let text = format!(
            "CommandMap SELECT_TEAM1\r\n  Key = KEY_KP1\r\n  Transition = DOWN\r\n  Modifiers = NONE\r\n  UseableIn = GAME\r\nEnd\r\n\r\n\
             {HOTKEYS_LAUNCHER_PART}\r\n\
             CommandMap SELECT_TEAM1\r\n  Key = KEY_1\r\n  Transition = DOWN\r\n  Modifiers = NONE\r\n  UseableIn = GAME\r\nEnd\r\n\r\n\
             CommandMap VIEW_COMMAND_CENTER\r\n  Key = KEY_H\r\n  Transition = DOWN\r\n  Modifiers = NONE\r\n  UseableIn = GAME\r\nEnd\r\n"
        );
        let parsed = HotkeysIni::parse(&text, &rows);
        assert!(parsed.launcher_part.contains("VIEW_COMMAND_CENTER"));
        assert_eq!(
            parsed
                .launcher_commands
                .get("VIEW_COMMAND_CENTER")
                .map(|b| b.key.as_str()),
            Some("KEY_H")
        );
        let formatted = parsed.format(&rows);
        // Player override strips the same name from launcher part.
        let after = formatted.split(HOTKEYS_LAUNCHER_PART).nth(1).unwrap_or("");
        assert!(!after.contains("CommandMap SELECT_TEAM1"));
        assert!(after.contains("VIEW_COMMAND_CENTER"));
    }

    #[test]
    fn default_erase_for_launcher_default() {
        let rows = sample_rows();
        let text = "CommandMap SELECT_NEXT_IDLE_WORKER\r\n  Key = KEY_I\r\n  Transition = DOWN\r\n  Modifiers = NONE\r\n  UseableIn = GAME\r\nEnd\r\n";
        let parsed = HotkeysIni::parse(text, &rows);
        assert!(!parsed.commands.contains_key("SELECT_NEXT_IDLE_WORKER"));
    }

    #[test]
    fn chord_text_examples() {
        assert_eq!(
            chord_text(&HotkeyBinding::new("KEY_F", "ALT")),
            "Alt + F"
        );
        assert_eq!(chord_text(&HotkeyBinding::new("", "CTRL")), "Ctrl");
        assert_eq!(chord_text(&HotkeyBinding::none()), "");
    }

    #[test]
    fn empty_chord_writes_useable_none() {
        let rows = sample_rows();
        let mut file = HotkeysIni::default_file();
        file.commands
            .insert("SELECT_TEAM1".into(), HotkeyBinding::none());
        let formatted = file.format(&rows);
        assert!(formatted.contains("UseableIn = NONE"));
        assert!(formatted.contains("Key = KEY_NONE"));
    }
}
