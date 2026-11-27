//! Command catalog for the Hotkeys tab (`Hotkeys_commandRows` in HotKey.cpp).

use crate::big_archive;
use crate::hotkeys_ini::{is_key_name, FormatRow, HotkeyBinding};
use std::fs;
use std::path::{Path, PathBuf};

#[derive(Clone, Debug)]
pub struct CommandRow {
    pub id: String,
    pub binding: HotkeyBinding,
    pub usable_in: String,
    pub category: String,
    pub label: String,
    pub pair: String,
    pub bar_only: bool,
    pub hold: bool,
    pub launcher_default: bool,
}

impl CommandRow {
    pub fn to_format_row(&self) -> FormatRow {
        FormatRow {
            id: self.id.clone(),
            binding: self.binding.clone(),
            usable_in: self.usable_in.clone(),
            pair: self.pair.clone(),
            bar_only: self.bar_only,
            launcher_default: self.launcher_default,
        }
    }

    pub fn display_name(&self) -> String {
        command_display_name(self)
    }
}

#[derive(Clone, Debug, Default)]
pub struct CommandCatalog {
    pub rows: Vec<CommandRow>,
    pub loaded_command_map: bool,
    pub note: String,
}

impl CommandCatalog {
    pub fn load(game_exe: &Path) -> Self {
        let map_text = load_command_map_text(game_exe);
        let loaded = map_text.is_some();
        let rows = command_rows(map_text.as_deref().unwrap_or(""));
        let note = if loaded {
            String::new()
        } else {
            "Shipped CommandMap.ini not found beside generals.exe; showing unbound and hold commands only."
                .to_string()
        };
        Self {
            rows,
            loaded_command_map: loaded,
            note,
        }
    }

    pub fn format_rows(&self) -> Vec<FormatRow> {
        self.rows.iter().map(CommandRow::to_format_row).collect()
    }

    /// Rows shown on the Options-style commands list (skips barOnly).
    pub fn list_rows(&self) -> impl Iterator<Item = (usize, &CommandRow)> {
        self.rows
            .iter()
            .enumerate()
            .filter(|(_, r)| !r.bar_only)
    }
}

fn load_command_map_text(game_exe: &Path) -> Option<String> {
    let root = game_exe.parent()?;
    let langs = ["English", "German", "French", "Spanish", "Italian", "Korean", "Chinese", "Japanese", "Polish", "Russian", "Ukrainian", "Turkish"];
    for lang in langs {
        let loose = root.join("Data").join(lang).join("CommandMap.ini");
        if let Ok(text) = fs::read_to_string(&loose) {
            return Some(text);
        }
    }
    // Language BIG archives (EnglishZH.big etc.)
    let mut bigs: Vec<PathBuf> = fs::read_dir(root)
        .ok()?
        .filter_map(|e| e.ok())
        .map(|e| e.path())
        .filter(|p| {
            p.extension()
                .and_then(|e| e.to_str())
                .is_some_and(|e| e.eq_ignore_ascii_case("big"))
        })
        .collect();
    bigs.sort_by_key(|p| {
        let name = p
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or("")
            .to_ascii_lowercase();
        (!name.starts_with("patch"), name)
    });
    for lang in langs {
        let member = format!("Data\\{lang}\\CommandMap.ini");
        for big in &bigs {
            if let Some(bytes) = big_archive::read_member(big, &member) {
                return Some(String::from_utf8_lossy(&bytes).into_owned());
            }
        }
    }
    None
}

fn command_rows(command_map_text: &str) -> Vec<CommandRow> {
    let mut rows = Vec::new();
    for block in parse_command_map_blocks(command_map_text) {
        let key = block.field("Key", "");
        if block.block_type != "CommandMap"
            || block.name.starts_with("DEMO_")
            || block.name.starts_with("DEBUG_")
            || block.name.starts_with("CHEAT_")
            || block.name.starts_with("END_")
            || !is_key_name(&key)
        {
            continue;
        }
        let mut modifiers = block.field("Modifiers", "NONE");
        if modifiers == "NONE"
            && matches!(
                key.as_str(),
                "KEY_UP" | "KEY_DOWN" | "KEY_LEFT" | "KEY_RIGHT"
            )
        {
            modifiers = "CTRL".to_string();
        }
        let mut row = command_row(&block.name, &block.field("Category", "MISC"), &key, &modifiers);
        row.usable_in = block.field("UseableIn", "GAME");
        row.label = block.field("DisplayName", "");
        if block.name.starts_with("BEGIN_") {
            row.pair = format!("END_{}", &block.name[6..]);
        }
        rows.push(row);
    }

    let mut unbound = Vec::new();
    const SELECTION: &[&str] = &[
        "SELECT_ALL",
        "SELECT_ALL_MILITARY",
        "SELECT_ALL_VEHICLES",
        "SELECT_ALL_AIRCRAFT",
        "SELECT_ALL_BARRACKS",
        "SELECT_ALL_WARFACTORIES",
        "SELECT_ALL_AIRFIELDS",
        "SELECT_NEXT_IDLE_WORKER",
        "SELECT_NEXT_IDLE_UNIT",
        "SELECT_NEXT_IDLE_AIRCRAFT",
        "SELECT_NEXT_IDLE_VEHICLE",
        "SELECT_NEXT_IDLE_INFANTRY",
        "SELECT_ALL_IDLE_UNITS",
        "SELECT_ALL_IDLE_AIRCRAFT",
        "SELECT_ALL_IDLE_VEHICLES",
    ];
    for id in SELECTION {
        unbound.push(command_row(id, "SELECTION", "", "NONE"));
    }
    unbound.push(command_row("TOGGLE_PAUSE", "INTERFACE", "", "NONE"));
    unbound.push(command_row("TOGGLE_PURCHASE_SCIENCE", "INTERFACE", "", "NONE"));
    unbound.push(command_row("TOGGLE_COMMAND_TAB_BUILDINGS", "INTERFACE", "", "NONE"));
    unbound.push(command_row("TOGGLE_COMMAND_TAB_GROUND", "INTERFACE", "", "NONE"));
    unbound.push(command_row("TOGGLE_COMMAND_TAB_AIRCRAFT", "INTERFACE", "", "NONE"));
    unbound.push(command_row("TOGGLE_COMMAND_TAB_DEFENSE", "INTERFACE", "", "NONE"));
    unbound.push(command_row("SIGNAL_ATTACK", "INFORMATION", "", "NONE"));
    unbound.push(command_row("SIGNAL_DEFEND", "INFORMATION", "", "NONE"));
    unbound.push(command_row("SIGNAL_ATTENTION", "INFORMATION", "", "NONE"));
    unbound.push(command_row("REQUEST_MONEY", "INFORMATION", "", "NONE"));
    unbound.push(command_row("AUTO_GARRISON", "CONTROL", "", "NONE"));
    unbound.push(command_row("AUTO_REPAIR", "CONTROL", "", "NONE"));
    const ORDERS: &[&str] = &[
        "TOGGLE_ATTACKMOVE",
        "TOGGLE_FORCEATTACK",
        "TOGGLE_GUARD",
        "TOGGLE_MOVE",
        "HOLD_POSITION",
    ];
    for id in ORDERS {
        unbound.push(command_row(id, "CONTROL", "", "NONE"));
    }
    for slot in 1..=8 {
        unbound.push(command_row(
            &format!("SHORTCUT_SLOT{slot:02}"),
            "SHORTCUTS",
            "",
            "NONE",
        ));
    }
    for slot in 1..=18 {
        unbound.push(command_row(
            &format!("COMMAND_SLOT{slot:02}"),
            "GRID",
            "",
            "NONE",
        ));
    }
    const OBSERVER: &[(&str, &str)] = &[
        ("OBSERVER_CAMERA_FREE", "KEY_F"),
        ("OBSERVER_CAMERA_FOLLOW", "KEY_G"),
        ("OBSERVER_CAMERA_DIRECTOR", "KEY_D"),
        ("OBSERVER_VISION_ALL", "KEY_A"),
        ("OBSERVER_VISION_TEAM", "KEY_T"),
        ("OBSERVER_VISION_PLAYER", "KEY_P"),
        ("OBSERVER_TOGGLE_RADAR", "KEY_1"),
        ("OBSERVER_TOGGLE_BOARD", "KEY_2"),
        ("OBSERVER_TOGGLE_DOSSIER", "KEY_3"),
        ("OBSERVER_TOGGLE_HUD", "KEY_0"),
        ("OBSERVER_NEXT_SEAT", "KEY_RIGHT"),
        ("OBSERVER_PREV_SEAT", "KEY_LEFT"),
        ("OBSERVER_NEXT_STAT", "KEY_DOWN"),
        ("OBSERVER_PREV_STAT", "KEY_UP"),
        ("OBSERVER_TOGGLE_STANDINGS", "KEY_S"),
        ("OBSERVER_VISION_CYCLE", "KEY_V"),
    ];
    for (id, key) in OBSERVER {
        unbound.push(command_row(id, "OBSERVER", key, "ALT"));
    }

    const DEFAULTS: &[(&str, &str, &str)] = &[
        ("SELECT_NEXT_IDLE_WORKER", "KEY_I", "NONE"),
        ("SIGNAL_ATTACK", "KEY_Z", "ALT"),
        ("SIGNAL_DEFEND", "KEY_X", "ALT"),
        ("SIGNAL_ATTENTION", "KEY_C", "ALT"),
        ("TOGGLE_COMMAND_TAB_BUILDINGS", "KEY_Q", "CTRL"),
        ("TOGGLE_COMMAND_TAB_GROUND", "KEY_W", "CTRL"),
        ("TOGGLE_COMMAND_TAB_AIRCRAFT", "KEY_E", "CTRL"),
        ("TOGGLE_COMMAND_TAB_DEFENSE", "KEY_R", "CTRL"),
    ];
    for row in &mut unbound {
        for (id, key, mods) in DEFAULTS {
            if row.id == *id {
                row.binding = HotkeyBinding::new(*key, *mods);
                row.launcher_default = true;
            }
        }
    }

    const HOLDS: &[(&str, &str)] = &[
        ("FORCEATTACK", "CTRL"),
        ("WAYPOINTS", "ALT"),
        ("PREFER_SELECTION", "SHIFT"),
    ];
    for (i, (name, mods)) in HOLDS.iter().enumerate() {
        let mut hold = command_row(&format!("BEGIN_{name}"), "CONTROL", "", mods);
        hold.pair = format!("END_{name}");
        hold.bar_only = i == 0;
        hold.hold = true;
        unbound.push(hold);
    }

    let mut all = rows;
    for extra in unbound {
        if !all.iter().any(|r| r.id == extra.id) {
            all.push(extra);
        }
    }
    all
}

fn command_row(id: &str, category: &str, key: &str, modifiers: &str) -> CommandRow {
    CommandRow {
        id: id.to_string(),
        binding: HotkeyBinding::new(key, modifiers),
        usable_in: "GAME".to_string(),
        category: category.to_string(),
        label: String::new(),
        pair: String::new(),
        bar_only: false,
        hold: false,
        launcher_default: false,
    }
}

fn command_display_name(row: &CommandRow) -> String {
    const FAMILIES: &[(&str, &str)] = &[
        ("SAVE_VIEW", "Set bookmark {}"),
        ("VIEW_VIEW", "Go to bookmark {}"),
        ("ADD_TEAM", "Add selection to team {}"),
        ("SHORTCUT_SLOT", "General's power {}"),
        ("COMMAND_SLOT", "Command bar place {}"),
    ];
    for (prefix, template) in FAMILIES {
        if let Some(rest) = row.id.strip_prefix(prefix) {
            if !rest.is_empty() && rest.chars().all(|c| c.is_ascii_digit()) {
                if let Ok(n) = rest.parse::<i32>() {
                    return template.replace("{}", &n.to_string());
                }
            }
        }
    }
    if let Some(name) = known_command_name(&row.id) {
        return name.to_string();
    }
    if !row.label.is_empty() {
        if let Some(pretty) = row.label.strip_prefix("GUI:") {
            return prettify_id(pretty);
        }
        return prettify_id(&row.label);
    }
    prettify_id(&row.id)
}

fn known_command_name(id: &str) -> Option<&'static str> {
    Some(match id {
        "SELECT_ALL" => "Select all",
        "SELECT_ALL_MILITARY" => "Select all infantry",
        "SELECT_ALL_VEHICLES" => "Select all vehicles",
        "SELECT_ALL_AIRCRAFT" => "Select all aircraft",
        "SELECT_ALL_BARRACKS" => "Select all barracks",
        "SELECT_ALL_WARFACTORIES" => "Select all war factories",
        "SELECT_ALL_AIRFIELDS" => "Select all airfields",
        "SELECT_NEXT_IDLE_WORKER" => "Next idle worker",
        "SELECT_NEXT_IDLE_UNIT" => "Next idle unit",
        "SELECT_NEXT_IDLE_AIRCRAFT" => "Next idle aircraft",
        "SELECT_NEXT_IDLE_VEHICLE" => "Next idle vehicle",
        "SELECT_NEXT_IDLE_INFANTRY" => "Next idle infantry",
        "SELECT_ALL_IDLE_UNITS" => "Select all idle units",
        "SELECT_ALL_IDLE_AIRCRAFT" => "Select all idle aircraft",
        "SELECT_ALL_IDLE_VEHICLES" => "Select all idle vehicles",
        "SELECT_TEAM1" => "Select team 1",
        "SELECT_TEAM2" => "Select team 2",
        "SELECT_TEAM3" => "Select team 3",
        "SELECT_TEAM4" => "Select team 4",
        "SELECT_TEAM5" => "Select team 5",
        "SELECT_TEAM6" => "Select team 6",
        "SELECT_TEAM7" => "Select team 7",
        "SELECT_TEAM8" => "Select team 8",
        "SELECT_TEAM9" => "Select team 9",
        "SELECT_TEAM0" => "Select team 10",
        "CREATE_TEAM1" => "Create team 1",
        "CREATE_TEAM2" => "Create team 2",
        "CREATE_TEAM3" => "Create team 3",
        "CREATE_TEAM4" => "Create team 4",
        "CREATE_TEAM5" => "Create team 5",
        "CREATE_TEAM6" => "Create team 6",
        "CREATE_TEAM7" => "Create team 7",
        "CREATE_TEAM8" => "Create team 8",
        "CREATE_TEAM9" => "Create team 9",
        "CREATE_TEAM0" => "Create team 10",
        "VIEW_COMMAND_CENTER" => "View command center",
        "VIEW_LAST_RADAR_EVENT" => "View last radar event",
        "SCATTER" => "Scatter",
        "STOP" => "Stop",
        "GUARD" => "Guard",
        "ATTACK_MOVE" | "TOGGLE_ATTACKMOVE" => "Attack move",
        "TOGGLE_FORCEATTACK" => "Force attack",
        "TOGGLE_GUARD" => "Guard (order)",
        "TOGGLE_MOVE" => "Move",
        "HOLD_POSITION" => "Hold position",
        "BEGIN_WAYPOINTS" => "Waypoints (hold)",
        "BEGIN_PREFER_SELECTION" => "Add to selection (hold)",
        "BEGIN_FORCEATTACK" => "Force attack (hold)",
        "SIGNAL_ATTACK" => "Signal attack",
        "SIGNAL_DEFEND" => "Signal defend",
        "SIGNAL_ATTENTION" => "Signal look here",
        "REQUEST_MONEY" => "Request money",
        "TOGGLE_PAUSE" => "Pause",
        "TOGGLE_PURCHASE_SCIENCE" => "General's promotions",
        "TOGGLE_COMMAND_TAB_BUILDINGS" => "Buildings tab",
        "TOGGLE_COMMAND_TAB_GROUND" => "Ground units tab",
        "TOGGLE_COMMAND_TAB_AIRCRAFT" => "Aircraft tab",
        "TOGGLE_COMMAND_TAB_DEFENSE" => "Defense tab",
        "TAKE_SCREENSHOT" => "Take screenshot",
        "AUTO_GARRISON" => "Auto garrison",
        "AUTO_REPAIR" => "Go get repaired or healed",
        "OBSERVER_CAMERA_FREE" => "Observer free camera",
        "OBSERVER_CAMERA_FOLLOW" => "Observer follow",
        "OBSERVER_CAMERA_DIRECTOR" => "Observer director",
        "OBSERVER_VISION_ALL" => "Observer vision all",
        "OBSERVER_VISION_TEAM" => "Observer vision team",
        "OBSERVER_VISION_PLAYER" => "Observer vision player",
        "OBSERVER_TOGGLE_RADAR" => "Observer toggle radar",
        "OBSERVER_TOGGLE_BOARD" => "Observer toggle board",
        "OBSERVER_TOGGLE_DOSSIER" => "Observer toggle dossier",
        "OBSERVER_TOGGLE_HUD" => "Observer toggle HUD",
        "OBSERVER_NEXT_SEAT" => "Observer next seat",
        "OBSERVER_PREV_SEAT" => "Observer previous seat",
        "OBSERVER_NEXT_STAT" => "Observer next stat",
        "OBSERVER_PREV_STAT" => "Observer previous stat",
        "OBSERVER_TOGGLE_STANDINGS" => "Observer standings",
        "OBSERVER_VISION_CYCLE" => "Observer cycle vision",
        _ => return None,
    })
}

fn prettify_id(id: &str) -> String {
    id.split('_')
        .filter(|p| !p.is_empty())
        .map(|p| {
            let mut chars = p.chars();
            match chars.next() {
                Some(c) => format!("{}{}", c.to_ascii_uppercase(), chars.as_str().to_ascii_lowercase()),
                None => String::new(),
            }
        })
        .collect::<Vec<_>>()
        .join(" ")
}

pub fn category_label(category: &str) -> &'static str {
    match category {
        "SELECTION" => "Selection",
        "TEAM" => "Teams",
        "INFORMATION" => "Signals and beacons",
        "CONTROL" => "Orders",
        "INTERFACE" => "Interface",
        "SHORTCUTS" => "General's powers",
        "GRID" => "Command bar by place",
        "MISC" => "Camera and chat",
        "OBSERVER" => "Observer",
        _ => "Misc",
    }
}

pub const CATEGORY_ORDER: &[&str] = &[
    "SELECTION",
    "TEAM",
    "INFORMATION",
    "CONTROL",
    "INTERFACE",
    "SHORTCUTS",
    "GRID",
    "MISC",
    "OBSERVER",
];

struct MapBlock {
    block_type: String,
    name: String,
    fields: Vec<(String, String)>,
}

impl MapBlock {
    fn field(&self, key: &str, otherwise: &str) -> String {
        let want = key.to_ascii_lowercase();
        for (k, v) in &self.fields {
            if k.to_ascii_lowercase() == want {
                return v.clone();
            }
        }
        otherwise.to_string()
    }
}

fn parse_command_map_blocks(text: &str) -> Vec<MapBlock> {
    let mut blocks = Vec::new();
    let mut open = false;
    let mut depth = 0i32;
    let mut block = MapBlock {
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
        let word_end = line
            .find(|c: char| c == ' ' || c == '\t' || c == '=')
            .unwrap_or(line.len());
        let word = &line[..word_end];
        if !open {
            let rest = line[word.len()..].trim();
            let name_end = rest
                .find(|c: char| c == ' ' || c == '\t')
                .unwrap_or(rest.len());
            block = MapBlock {
                block_type: word.to_string(),
                name: rest[..name_end].to_string(),
                fields: Vec::new(),
            };
            open = true;
            depth = 0;
            continue;
        }
        if word.eq_ignore_ascii_case("end") {
            if depth == 0 {
                blocks.push(block);
                block = MapBlock {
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn unbound_rows_present_without_map() {
        let rows = command_rows("");
        assert!(rows.iter().any(|r| r.id == "SELECT_NEXT_IDLE_WORKER"));
        assert!(rows.iter().any(|r| r.id == "BEGIN_WAYPOINTS" && r.hold));
        assert!(rows.iter().any(|r| r.id == "BEGIN_FORCEATTACK" && r.bar_only));
        let idle = rows
            .iter()
            .find(|r| r.id == "SELECT_NEXT_IDLE_WORKER")
            .unwrap();
        assert!(idle.launcher_default);
        assert_eq!(idle.binding.key, "KEY_I");
    }

    #[test]
    fn command_map_filters_demo_and_pairs() {
        let text = "CommandMap DEMO_INSTANT_QUIT\r\n  Key = KEY_BACKSPACE\r\n  Modifiers = SHIFT_CTRL\r\nEnd\r\n\
                    CommandMap SELECT_TEAM1\r\n  Key = KEY_1\r\n  Modifiers = NONE\r\n  Category = TEAM\r\n  DisplayName = GUI:SelectTeam1\r\nEnd\r\n\
                    CommandMap BEGIN_CAMERA_ROTATE_LEFT\r\n  Key = KEY_KP4\r\n  Modifiers = NONE\r\nEnd\r\n\
                    CommandMap END_CAMERA_ROTATE_LEFT\r\n  Key = KEY_KP4\r\n  Transition = UP\r\n  Modifiers = NONE\r\nEnd\r\n";
        let rows = command_rows(text);
        assert!(!rows.iter().any(|r| r.id.starts_with("DEMO_")));
        assert!(!rows.iter().any(|r| r.id.starts_with("END_")));
        let team = rows.iter().find(|r| r.id == "SELECT_TEAM1").unwrap();
        assert_eq!(team.category, "TEAM");
        let cam = rows
            .iter()
            .find(|r| r.id == "BEGIN_CAMERA_ROTATE_LEFT")
            .unwrap();
        assert_eq!(cam.pair, "END_CAMERA_ROTATE_LEFT");
    }
}
