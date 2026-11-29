//! Command catalog for the Hotkeys tab (`Hotkeys_commandRows` in HotKey.cpp).

use crate::big_archive;
use crate::command_bar::HotkeyScheme;
use crate::hotkeys_ini::{can_clash, is_key_name, FormatRow, HotkeyBinding};
use std::fs;
use std::path::{Path, PathBuf};

/// Options.ini TextLanguage index → Data\<lang>\CommandMap.ini (same order as TEXT_LANGUAGE_ITEMS).
const TEXT_LANGUAGES: &[&str] = &[
    "English", "German", "French", "Russian", "Turkish", "Ukrainian",
];

/// Red Alert scheme keys (`HotkeyScheme.cpp` RED_ALERT_KEYS): command, KEY_, modifiers.
const RED_ALERT_KEYS: &[(&str, &str, &str)] = &[
    ("TOGGLE_COMMAND_TAB_BUILDINGS", "KEY_Q", "NONE"),
    ("TOGGLE_COMMAND_TAB_GROUND", "KEY_W", "NONE"),
    ("TOGGLE_COMMAND_TAB_AIRCRAFT", "KEY_E", "NONE"),
    ("TOGGLE_COMMAND_TAB_DEFENSE", "KEY_R", "NONE"),
    ("REPAIR_MODE", "KEY_K", "NONE"),
    ("SELL_MODE", "KEY_L", "NONE"),
    ("DEPLOY", "KEY_D", "NONE"),
    ("SELECT_MATCHING_UNITS", "KEY_T", "NONE"),
    ("SELECT_ALL", "KEY_P", "NONE"),
    ("SELECT_NEXT_UNIT", "KEY_N", "NONE"),
    ("SELECT_PREV_UNIT", "KEY_M", "NONE"),
    ("BEGIN_WAYPOINTS_KEY", "KEY_Z", "NONE"),
    ("ALL_CHEER", "KEY_F5", "NONE"),
    ("SIGNAL_ATTACK", "KEY_F6", "NONE"),
    ("SIGNAL_DEFEND", "KEY_F7", "NONE"),
    ("SIGNAL_ATTENTION", "KEY_F8", "NONE"),
    ("PLACE_BEACON", "KEY_B", "NONE"),
    ("VIEW_VIEW5", "", "NONE"),
    ("VIEW_VIEW6", "", "NONE"),
    ("VIEW_VIEW7", "", "NONE"),
    ("VIEW_VIEW8", "", "NONE"),
    ("SAVE_VIEW5", "", "NONE"),
    ("SAVE_VIEW6", "", "NONE"),
    ("SAVE_VIEW7", "", "NONE"),
    ("SAVE_VIEW8", "", "NONE"),
    ("SELECT_ALL_AIRCRAFT", "", "NONE"),
    ("COMMAND_SLOT01", "KEY_Q", "ALT"),
    ("COMMAND_SLOT02", "KEY_W", "ALT"),
    ("COMMAND_SLOT03", "KEY_E", "ALT"),
    ("COMMAND_SLOT04", "KEY_R", "ALT"),
    ("COMMAND_SLOT05", "KEY_T", "ALT"),
    ("COMMAND_SLOT06", "KEY_Y", "ALT"),
    ("COMMAND_SLOT07", "KEY_U", "ALT"),
    ("COMMAND_SLOT08", "KEY_I", "ALT"),
    ("COMMAND_SLOT09", "KEY_O", "ALT"),
    ("COMMAND_SLOT10", "KEY_P", "ALT"),
    ("COMMAND_SLOT11", "KEY_A", "ALT"),
    ("COMMAND_SLOT12", "KEY_S", "ALT"),
    ("COMMAND_SLOT13", "KEY_D", "ALT"),
    ("COMMAND_SLOT14", "KEY_F", "ALT"),
    ("SHORTCUT_SLOT01", "KEY_F1", "SHIFT"),
    ("SHORTCUT_SLOT02", "KEY_F2", "SHIFT"),
    ("SHORTCUT_SLOT03", "KEY_F3", "SHIFT"),
    ("SHORTCUT_SLOT04", "KEY_F4", "SHIFT"),
    ("SHORTCUT_SLOT05", "KEY_F5", "SHIFT"),
    ("SHORTCUT_SLOT06", "KEY_F6", "SHIFT"),
    ("SHORTCUT_SLOT07", "KEY_F7", "SHIFT"),
    ("SHORTCUT_SLOT08", "KEY_F8", "SHIFT"),
    ("TOGGLE_PURCHASE_SCIENCE", "KEY_G", "CTRL"),
];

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
    /// `text_language` is Options.ini TextLanguage (0 = English), matching the game's CommandMap.
    pub fn load_with(game_exe: &Path, text_language: i32) -> Self {
        let preferred = TEXT_LANGUAGES
            .get(text_language as usize)
            .copied()
            .unwrap_or("English");
        let map_text = load_command_map_text(game_exe, preferred);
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

    /// Apply HudLayout's keyboard scheme to row defaults (`HotkeyScheme_applyToRows`).
    pub fn apply_scheme(&mut self, scheme: HotkeyScheme) {
        apply_scheme_to_rows(&mut self.rows, scheme);
    }
}

fn load_command_map_text(game_exe: &Path, preferred: &str) -> Option<String> {
    let root = game_exe.parent()?;
    let mut langs: Vec<&str> = Vec::with_capacity(TEXT_LANGUAGES.len() + 1);
    langs.push(preferred);
    if preferred != "English" {
        langs.push("English");
    }
    for lang in TEXT_LANGUAGES {
        if *lang != preferred && *lang != "English" {
            langs.push(lang);
        }
    }
    for lang in &langs {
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
    for lang in &langs {
        let member = format!("Data\\{lang}\\CommandMap.ini");
        for big in &bigs {
            if let Some(bytes) = big_archive::read_member(big, &member) {
                return Some(String::from_utf8_lossy(&bytes).into_owned());
            }
        }
    }
    None
}

fn apply_scheme_to_rows(rows: &mut Vec<CommandRow>, scheme: HotkeyScheme) {
    if scheme != HotkeyScheme::RedAlert {
        return;
    }
    for row in rows.iter_mut() {
        row.launcher_default = false;
    }
    let mut in_table = vec![false; rows.len()];
    for &(command, key, modifiers) in RED_ALERT_KEYS {
        let at = match rows.iter().position(|r| r.id == command) {
            Some(at) => at,
            None => {
                let begin = command.starts_with("BEGIN_");
                let mut row = command_row(
                    command,
                    if begin || command == "DEPLOY" {
                        "CONTROL"
                    } else {
                        "INTERFACE"
                    },
                    "",
                    "NONE",
                );
                if begin {
                    row.pair = format!("END_{}", &command[6..]);
                }
                rows.push(row);
                in_table.push(false);
                rows.len() - 1
            }
        };
        rows[at].binding = if key.is_empty() {
            HotkeyBinding::none()
        } else {
            HotkeyBinding::new(key, modifiers)
        };
        in_table[at] = true;
    }
    for each in 0..rows.len() {
        if in_table[each] || rows[each].binding.key.is_empty() {
            continue;
        }
        let binding = rows[each].binding.clone();
        let id = rows[each].id.clone();
        for &(command, key, modifiers) in RED_ALERT_KEYS {
            if key.is_empty() {
                continue;
            }
            if binding == HotkeyBinding::new(key, modifiers) && can_clash(&id, command) {
                rows[each].binding = HotkeyBinding::none();
                break;
            }
        }
    }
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
    const RA3_ORDERS: &[&str] = &[
        "WAYPOINT_PLANNING",
        "STANCE_AGGRESSIVE",
        "STANCE_GUARD",
        "STANCE_HOLD_GROUND",
        "STANCE_HOLD_FIRE",
        "TOGGLE_CRUSH_MOVE",
        "TOGGLE_REVERSE_MOVE",
    ];
    for id in RA3_ORDERS {
        unbound.push(command_row(id, "CONTROL", "", "NONE"));
    }
    unbound.push(command_row("TOGGLE_UNIT_ORDER_GRID", "CONTROL", "", "NONE"));
    unbound.push(command_row("CYCLE_AIRBORNE_FORMATION", "CONTROL", "", "NONE"));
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
        ("TOGGLE_UNIT_ORDER_GRID", "KEY_Z", "SHIFT"),
        ("SIGNAL_DEFEND", "KEY_X", "ALT"),
        ("SIGNAL_ATTENTION", "KEY_C", "ALT"),
        ("TOGGLE_COMMAND_TAB_BUILDINGS", "KEY_Q", "CTRL"),
        ("TOGGLE_COMMAND_TAB_GROUND", "KEY_W", "CTRL"),
        ("TOGGLE_COMMAND_TAB_AIRCRAFT", "KEY_E", "CTRL"),
        ("TOGGLE_COMMAND_TAB_DEFENSE", "KEY_R", "CTRL"),
        ("CYCLE_AIRBORNE_FORMATION", "KEY_F", "SHIFT_CTRL"),
        ("WAYPOINT_PLANNING", "KEY_Z", "CTRL"),
        ("STANCE_AGGRESSIVE", "KEY_A", "ALT"),
        ("STANCE_GUARD", "KEY_G", "ALT"),
        ("STANCE_HOLD_GROUND", "KEY_D", "ALT"),
        ("STANCE_HOLD_FIRE", "KEY_F", "ALT"),
        ("TOGGLE_CRUSH_MOVE", "KEY_C", "NONE"),
        ("TOGGLE_REVERSE_MOVE", "KEY_D", "NONE"),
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
        "TOGGLE_UNIT_ORDER_GRID" => "Unit order grid",
        "CYCLE_AIRBORNE_FORMATION" => "Cycle airborne formation",
        "HOLD_POSITION" => "Hold position",
        "WAYPOINT_PLANNING" => "Waypoint Planning & Patrol",
        "STANCE_AGGRESSIVE" => "Aggressive Stance",
        "STANCE_GUARD" => "Guard Stance",
        "STANCE_HOLD_GROUND" => "Hold Ground Stance",
        "STANCE_HOLD_FIRE" => "Hold Fire",
        "TOGGLE_CRUSH_MOVE" => "Crush Move",
        "TOGGLE_REVERSE_MOVE" => "Reverse Move",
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
    fn red_alert_scheme_moves_tabs_to_bare_letters() {
        let mut rows = command_rows("");
        apply_scheme_to_rows(&mut rows, HotkeyScheme::RedAlert);
        let buildings = rows
            .iter()
            .find(|r| r.id == "TOGGLE_COMMAND_TAB_BUILDINGS")
            .unwrap();
        assert_eq!(buildings.binding.key, "KEY_Q");
        assert_eq!(buildings.binding.modifiers, "NONE");
        assert!(!buildings.launcher_default);
        let select_all = rows.iter().find(|r| r.id == "SELECT_ALL").unwrap();
        assert_eq!(select_all.binding.key, "KEY_P");
    }

    #[test]
    fn ra3_orders_seven_registry_rows() {
        let rows = command_rows("");
        const RA3: &[&str] = &[
            "WAYPOINT_PLANNING",
            "STANCE_AGGRESSIVE",
            "STANCE_GUARD",
            "STANCE_HOLD_GROUND",
            "STANCE_HOLD_FIRE",
            "TOGGLE_CRUSH_MOVE",
            "TOGGLE_REVERSE_MOVE",
        ];
        for id in RA3 {
            let row = rows.iter().find(|r| r.id == *id).expect(id);
            assert_eq!(row.category, "CONTROL");
            assert!(row.launcher_default);
        }
        let guard_stance = rows.iter().find(|r| r.id == "STANCE_GUARD").unwrap();
        assert_eq!(guard_stance.binding.key, "KEY_G");
        assert_eq!(guard_stance.binding.modifiers, "ALT");
        let guard_order = rows.iter().find(|r| r.id == "TOGGLE_GUARD").unwrap();
        assert_ne!(guard_stance.binding, guard_order.binding);
        let hold_ground = rows.iter().find(|r| r.id == "STANCE_HOLD_GROUND").unwrap();
        let reverse_arm = rows.iter().find(|r| r.id == "TOGGLE_REVERSE_MOVE").unwrap();
        assert_eq!(hold_ground.binding.key, "KEY_D");
        assert_eq!(hold_ground.binding.modifiers, "ALT");
        assert_eq!(reverse_arm.binding.key, "KEY_D");
        assert_eq!(reverse_arm.binding.modifiers, "NONE");
        assert_ne!(hold_ground.binding, reverse_arm.binding);
    }

    #[test]
    fn cycle_airborne_formation_default_chord() {
        let rows = command_rows("");
        let cycle = rows
            .iter()
            .find(|r| r.id == "CYCLE_AIRBORNE_FORMATION")
            .expect("cycle airborne formation row");
        assert!(cycle.launcher_default);
        assert_eq!(cycle.binding.key, "KEY_F");
        assert_eq!(cycle.binding.modifiers, "SHIFT_CTRL");
        assert_eq!(command_display_name(cycle), "Cycle airborne formation");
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
