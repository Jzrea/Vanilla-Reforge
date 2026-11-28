//! Command-bar browser data: factions, objects, buttons, letter resolution (OptionsMenuHotkeys).

use crate::game_files::GameFiles;
use std::collections::HashMap;
use std::path::Path;

pub const BAR_SLOTS: usize = 18;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum HotkeyScheme {
    Classic,
    RedAlert,
}

impl HotkeyScheme {
    pub fn from_hud_layout(layout: i32) -> Self {
        // HUD_LAYOUT_SIDEBAR == 1 → Red Alert keys
        if layout == 1 {
            Self::RedAlert
        } else {
            Self::Classic
        }
    }

    pub fn fixed_letters(self) -> &'static str {
        match self {
            Self::Classic => "ASGYVNCH",
            Self::RedAlert => "ASGYVLCH",
        }
    }

    pub fn file_name(self) -> &'static str {
        match self {
            Self::Classic => "Hotkeys.ini",
            Self::RedAlert => "HotkeysRedAlert.ini",
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Default)]
pub enum GuiCommand {
    #[default]
    None,
    DozerConstruct,
    UnitBuild,
    PlayerUpgrade,
    ObjectUpgrade,
    AttackMove,
    Guard,
    Stop,
    Evacuate,
    SetRallyPoint,
    Sell,
    CombatDrop,
    ForceAttack,
    Other,
}

impl GuiCommand {
    fn from_ini(name: &str) -> Self {
        match name.to_ascii_uppercase().as_str() {
            "DOZER_CONSTRUCT" => Self::DozerConstruct,
            "UNIT_BUILD" => Self::UnitBuild,
            "PLAYER_UPGRADE" => Self::PlayerUpgrade,
            "OBJECT_UPGRADE" => Self::ObjectUpgrade,
            "ATTACK_MOVE" => Self::AttackMove,
            "GUARD" | "GUARD_WITHOUT_PURSUIT" | "GUARD_FLYING_UNITS_ONLY" => Self::Guard,
            "STOP" => Self::Stop,
            "EVACUATE" => Self::Evacuate,
            "SET_RALLY_POINT" => Self::SetRallyPoint,
            "SELL" => Self::Sell,
            "COMBATDROP" => Self::CombatDrop,
            "FORCE_ATTACK" => Self::ForceAttack,
            "" | "NONE" => Self::None,
            _ => Self::Other,
        }
    }
}

#[derive(Clone, Debug)]
pub struct BarButton {
    pub name: String,
    pub display_name: String,
    pub command: GuiCommand,
    /// Source CommandButton Object= (retained for diagnostics / future UI).
    #[allow(dead_code)]
    pub object: String,
    /// Raw TextLabel= before CSF resolve (retained for diagnostics / future UI).
    #[allow(dead_code)]
    pub text_label: String,
    pub button_image: String,
    pub label_hotkey: char,
    /// CommandSet slot index 0..BAR_SLOTS (retained for diagnostics / future UI).
    #[allow(dead_code)]
    pub slot: usize,
}

#[derive(Clone, Debug)]
pub struct BarObject {
    pub name: String,
    pub building: bool,
    pub slots: [Option<BarButton>; BAR_SLOTS],
}

#[derive(Clone, Debug)]
pub struct BarFaction {
    pub name: String,
    pub objects: Vec<BarObject>,
}

#[derive(Clone, Debug, Default)]
pub struct MappedImage {
    pub texture: String,
    pub texture_width: u32,
    pub texture_height: u32,
    pub left: u32,
    pub top: u32,
    pub right: u32,
    pub bottom: u32,
}

#[derive(Default)]
pub struct CommandBarCatalog {
    pub factions: Vec<BarFaction>,
    pub mapped_images: HashMap<String, MappedImage>,
    pub files: Option<GameFiles>,
    pub note: String,
}

impl CommandBarCatalog {
    /// `text_language` matches Options.ini TextLanguage (0 = English).
    /// `overlays` are selected mod version / patch / addon folders (later wins).
    pub fn load_with<P: AsRef<Path>>(
        game_exe: &Path,
        overlays: &[P],
        text_language: i32,
    ) -> Self {
        let files = GameFiles::open_with_overlays(game_exe, overlays);
        let strings = load_game_strings(&files, text_language);
        Self::from_files(files, &strings)
    }

    pub fn from_files(files: GameFiles, strings: &HashMap<String, String>) -> Self {
        let mut buttons = HashMap::<String, ButtonDef>::new();
        for path in ["Data/INI/CommandButton.ini", "Data/INI/CommandButtonReforged.ini"] {
            if let Some(text) = files.text(path) {
                merge_buttons(&mut buttons, &text);
            }
        }
        let mut sets = HashMap::<String, [Option<String>; BAR_SLOTS]>::new();
        for path in ["Data/INI/CommandSet.ini", "Data/INI/CommandSetReforged.ini"] {
            if let Some(text) = files.text(path) {
                merge_sets(&mut sets, &text);
            }
        }
        let mut objects = HashMap::<String, ObjectDef>::new();
        if let Some(text) = files.text("Data/INI/Default/Object.ini") {
            merge_objects(&mut objects, &text, false);
        }
        for path in files.list_ini("Data/INI/Object") {
            if let Some(text) = files.text(&path) {
                merge_objects(&mut objects, &text, false);
            }
        }
        for path in [
            "Data/INI/BalanceReforged.ini",
            "Data/INI/ObjectReforged.ini",
        ] {
            if let Some(text) = files.text(path) {
                merge_objects(&mut objects, &text, true);
            }
        }

        let mut templates = HashMap::<String, TemplateDef>::new();
        for path in [
            "Data/INI/Default/PlayerTemplate.ini",
            "Data/INI/PlayerTemplate.ini",
            "Data/INI/PlayerTemplateReforged.ini",
        ] {
            if let Some(text) = files.text(path) {
                merge_templates(&mut templates, &text);
            }
        }

        let factions = find_bars(&templates, &objects, &sets, &buttons, strings);
        let mapped_images = load_mapped_images(&files);
        let note = if factions.is_empty() {
            "Command bar data not found beside generals.exe (INIZH.big)."
                .to_string()
        } else {
            String::new()
        };
        Self {
            factions,
            mapped_images,
            files: Some(files),
            note,
        }
    }

    pub fn cameo_rgba(&self, button_image: &str) -> Option<(usize, usize, Vec<u8>)> {
        let files = self.files.as_ref()?;
        load_cameo_rgba(files, &self.mapped_images, button_image)
    }
}

#[derive(Clone, Debug, Default)]
struct ButtonDef {
    command: GuiCommand,
    object: String,
    text_label: String,
    button_image: String,
    script_only: bool,
}

#[derive(Clone, Debug, Default)]
struct ObjectDef {
    command_set: String,
    display_name: String,
    structure: bool,
}

#[derive(Clone, Debug, Default)]
struct TemplateDef {
    display_name: String,
    playable: bool,
    observer: bool,
    starting_building: String,
    starting_unit0: String,
}

fn find_bars(
    templates: &HashMap<String, TemplateDef>,
    objects: &HashMap<String, ObjectDef>,
    sets: &HashMap<String, [Option<String>; BAR_SLOTS]>,
    buttons: &HashMap<String, ButtonDef>,
    strings: &HashMap<String, String>,
) -> Vec<BarFaction> {
    let mut factions = Vec::new();
    let mut template_names: Vec<&String> = templates.keys().collect();
    template_names.sort();
    for key in template_names {
        let side = &templates[key];
        if !side.playable || side.observer {
            continue;
        }
        let mut faction = BarFaction {
            name: resolve_label(&side.display_name, strings).unwrap_or_else(|| prettify(key)),
            objects: Vec::new(),
        };
        let mut queue: Vec<String> = Vec::new();
        if !side.starting_building.is_empty() {
            queue.push(side.starting_building.clone());
        }
        if !side.starting_unit0.is_empty() {
            queue.push(side.starting_unit0.clone());
        }
        let mut seen = HashMap::<String, bool>::new();
        let mut built_by = HashMap::<String, String>::new();
        let mut at = 0usize;
        while at < queue.len() {
            let obj_name = queue[at].clone();
            at += 1;
            let lower = obj_name.to_ascii_lowercase();
            if seen.contains_key(&lower) {
                continue;
            }
            seen.insert(lower.clone(), true);
            let Some(obj) = objects.get(&lower) else {
                continue;
            };
            if obj.command_set.is_empty() {
                continue;
            }
            let Some(set) = sets.get(&obj.command_set.to_ascii_lowercase()) else {
                continue;
            };
            let mut slots: [Option<BarButton>; BAR_SLOTS] = std::array::from_fn(|_| None);
            let mut any = false;
            for slot in 0..BAR_SLOTS {
                let Some(btn_name) = &set[slot] else {
                    continue;
                };
                let Some(btn) = buttons.get(&btn_name.to_ascii_lowercase()) else {
                    continue;
                };
                if btn.script_only || btn.button_image.is_empty() {
                    continue;
                }
                any = true;
                let display = resolve_label(&btn.text_label, strings)
                    .map(|s| strip_ampersand(&s))
                    .unwrap_or_else(|| prettify(btn_name));
                let label_hotkey = resolve_label(&btn.text_label, strings)
                    .and_then(|s| ampersand_hotkey(&s))
                    .unwrap_or('\0');
                slots[slot] = Some(BarButton {
                    name: btn_name.clone(),
                    display_name: display.clone(),
                    command: btn.command,
                    object: btn.object.clone(),
                    text_label: btn.text_label.clone(),
                    button_image: btn.button_image.clone(),
                    label_hotkey,
                    slot,
                });
                if matches!(btn.command, GuiCommand::UnitBuild | GuiCommand::DozerConstruct)
                    && !btn.object.is_empty()
                {
                    queue.push(btn.object.clone());
                    built_by
                        .entry(btn.object.to_ascii_lowercase())
                        .or_insert(display);
                }
            }
            if !any {
                continue;
            }
            let mut name = resolve_label(&obj.display_name, strings).unwrap_or_default();
            if !shown_text(&name) {
                name = built_by
                    .get(&lower)
                    .cloned()
                    .unwrap_or_else(|| prettify(&obj_name));
            }
            faction.objects.push(BarObject {
                name,
                building: obj.structure,
                slots,
            });
        }
        if !faction.objects.is_empty() {
            factions.push(faction);
        }
    }
    factions
}

/// Player button overrides: lowercase name → letter (0 = none).
pub type ButtonKeyMap = HashMap<String, char>;

pub fn button_keys_from_draft<'a, I>(buttons: I) -> ButtonKeyMap
where
    I: IntoIterator<Item = (&'a String, &'a String)>,
{
    let mut keys = ButtonKeyMap::new();
    for (name, letter) in buttons {
        let lower = name.to_ascii_lowercase();
        let ch = letter
            .chars()
            .next()
            .filter(|c| c.is_ascii_alphanumeric())
            .map(|c| c.to_ascii_uppercase())
            .unwrap_or('\0');
        keys.insert(lower, ch);
    }
    keys
}

pub fn command_bar_upgrade_ranks(types: &[GuiCommand], ranks: &mut [i32]) {
    let mut upgrades = 0i32;
    for (slot, ty) in types.iter().enumerate() {
        let upgrade = matches!(ty, GuiCommand::PlayerUpgrade | GuiCommand::ObjectUpgrade);
        ranks[slot] = if upgrade {
            let r = upgrades;
            upgrades += 1;
            r
        } else {
            -1
        };
    }
}

pub fn command_bar_grid_key(bar_slot: usize, upgrade_rank: i32) -> char {
    const GRID_ROWS: [&str; 2] = ["QWERTYUIO", "ASDFGHJKL"];
    const GRID_UPGRADE: &str = "XCVBN";
    if bar_slot >= 2 * GRID_ROWS[0].len() {
        return '\0';
    }
    if upgrade_rank >= 0 {
        let u = upgrade_rank as usize;
        if u < GRID_UPGRADE.len() {
            return GRID_UPGRADE.as_bytes()[u] as char;
        }
    }
    GRID_ROWS[bar_slot % 2].as_bytes()[bar_slot / 2] as char
}

/// Fixed-order letter for this button type (0 if none). Combat drop → C only when that button exists.
pub fn fixed_button_key(lower_name: &str, command: GuiCommand, scheme: HotkeyScheme) -> char {
    let letters = scheme.fixed_letters().as_bytes();
    const FIXED_H_PREFIX: &str = "command_becomerealgla";
    const FIXED_H_BUTTONS: &[&str] = &[
        "command_upgradechinamines",
        "command_upgradeempmines",
        "command_upgradecamonetting",
        "command_upgradeglacamonetting",
        "command_upgradeglaworkerfakecommandset",
        "command_upgradeglaworkerrealcommandset",
    ];
    if lower_name.starts_with(FIXED_H_PREFIX) || FIXED_H_BUTTONS.contains(&lower_name) {
        return letters[7] as char; // FIXED_SWITCH
    }
    let idx = match command {
        GuiCommand::AttackMove => Some(0),
        GuiCommand::Stop => Some(1),
        GuiCommand::Guard => Some(2),
        GuiCommand::SetRallyPoint => Some(3),
        GuiCommand::Evacuate => Some(4),
        GuiCommand::Sell => Some(5),
        GuiCommand::CombatDrop => Some(6),
        _ => None,
    };
    idx.map(|i| letters[i] as char).unwrap_or('\0')
}

pub fn button_key_in(
    button_name: &str,
    label_key: char,
    command: GuiCommand,
    keys: &ButtonKeyMap,
    bar_slot: usize,
    upgrade_rank: i32,
    scheme: HotkeyScheme,
    fixed_order_keys: bool,
    command_bar_grid: bool,
) -> char {
    if command == GuiCommand::ForceAttack {
        return '\0';
    }
    let lower = button_name.to_ascii_lowercase();
    let mut letter = label_key;
    let chosen = find_player_slot_key(keys, &lower, bar_slot, &mut letter);
    if !chosen && command_bar_grid {
        let upgrade = matches!(
            command,
            GuiCommand::PlayerUpgrade | GuiCommand::ObjectUpgrade
        );
        return command_bar_grid_key(bar_slot, if upgrade { upgrade_rank } else { -1 });
    }
    if !chosen && fixed_order_keys {
        let fixed = fixed_button_key(&lower, command, scheme);
        if fixed != '\0' {
            return fixed;
        }
    }
    if letter >= 'a' && letter <= 'z' {
        letter = (letter as u8 - b'a' + b'A') as char;
    }
    if !chosen
        && letter != '\0'
        && letter.is_ascii()
        && ((fixed_order_keys && scheme.fixed_letters().contains(letter))
            || scheme_holds_letter(scheme, letter))
    {
        return '\0';
    }
    letter
}

fn scheme_holds_letter(scheme: HotkeyScheme, letter: char) -> bool {
    // Red Alert bare letters from HotkeyScheme.cpp RED_ALERT_KEYS (QWER / D / T P N M K L B Z)
    if scheme != HotkeyScheme::RedAlert {
        return false;
    }
    "QWERDTPNMKLBZ".contains(letter)
}

fn find_player_slot_key(
    keys: &ButtonKeyMap,
    bare: &str,
    bar_slot: usize,
    letter: &mut char,
) -> bool {
    let slot_key = format!("{}@{}", bare, bar_slot + 1);
    if let Some(ch) = keys.get(&slot_key) {
        *letter = *ch;
        return true;
    }
    if let Some(ch) = keys.get(bare) {
        *letter = *ch;
        return true;
    }
    false
}

pub fn bar_letter_for_slot(
    object: &BarObject,
    slot: usize,
    keys: &ButtonKeyMap,
    scheme: HotkeyScheme,
    fixed_order_keys: bool,
    command_bar_grid: bool,
) -> char {
    let Some(button) = object.slots[slot].as_ref() else {
        return '\0';
    };
    let mut types = [GuiCommand::None; BAR_SLOTS];
    let mut ranks = [0i32; BAR_SLOTS];
    for s in 0..BAR_SLOTS {
        types[s] = object.slots[s]
            .as_ref()
            .map(|b| b.command)
            .unwrap_or(GuiCommand::None);
    }
    command_bar_upgrade_ranks(&types, &mut ranks);
    button_key_in(
        &button.name,
        button.label_hotkey,
        button.command,
        keys,
        slot,
        ranks[slot],
        scheme,
        fixed_order_keys,
        command_bar_grid,
    )
}

pub fn bar_clashes(
    object: &BarObject,
    keys: &ButtonKeyMap,
    scheme: HotkeyScheme,
    fixed_order_keys: bool,
    command_bar_grid: bool,
) -> Vec<(char, Vec<String>)> {
    let mut by_key: HashMap<char, Vec<String>> = HashMap::new();
    for slot in 0..BAR_SLOTS {
        let Some(button) = object.slots[slot].as_ref() else {
            continue;
        };
        let letter = bar_letter_for_slot(
            object,
            slot,
            keys,
            scheme,
            fixed_order_keys,
            command_bar_grid,
        );
        if letter == '\0' {
            continue;
        }
        by_key
            .entry(letter)
            .or_default()
            .push(button.display_name.clone());
    }
    by_key
        .into_iter()
        .filter(|(_, names)| names.len() > 1)
        .collect()
}

pub fn file_button_name(button: &str) -> String {
    button.to_string()
}

fn load_mapped_images(files: &GameFiles) -> HashMap<String, MappedImage> {
    let mut out = HashMap::new();
    // MappedImages live under Data/INI/MappedImages and scattered INI; also INIZH root dumps.
    for path in files.list_ini("Data/INI/MappedImages") {
        if let Some(text) = files.text(&path) {
            merge_mapped_images(&mut out, &text);
        }
    }
    // Fallback: scan common INI that embed MappedImage (CommandButton art often in INIZH).
    for path in [
        "Data/INI/MappedImages/HandCreated/Echo.ini",
        "Data/INI/MappedImages/TextureSizes.ini",
    ] {
        if let Some(text) = files.text(path) {
            merge_mapped_images(&mut out, &text);
        }
    }
    // Many cameos sit in the big as Data/INI/MappedImages/*.ini — list_ini covers them.
    // Also parse any loose MappedImage blocks from a concatenated dump if present.
    if out.is_empty() {
        // Last resort: walk every INI path containing "mappedimage"
        for path in files.list_ini("Data/INI") {
            if path.to_ascii_lowercase().contains("mappedimage") {
                if let Some(text) = files.text(&path) {
                    merge_mapped_images(&mut out, &text);
                }
            }
        }
    }
    out
}

fn merge_mapped_images(out: &mut HashMap<String, MappedImage>, text: &str) {
    for block in top_level_blocks(text) {
        if !block.kind.eq_ignore_ascii_case("MappedImage") {
            continue;
        }
        let mut img = MappedImage::default();
        img.texture = block.field("Texture");
        img.texture_width = block.field("TextureWidth").parse().unwrap_or(0);
        img.texture_height = block.field("TextureHeight").parse().unwrap_or(0);
        let coords = block.field("Coords");
        parse_coords(&coords, &mut img);
        if !block.name.is_empty() {
            out.insert(block.name.to_ascii_lowercase(), img);
        }
    }
}

fn parse_coords(coords: &str, img: &mut MappedImage) {
    for part in coords.split_whitespace() {
        if let Some((k, v)) = part.split_once(':') {
            let n: u32 = v.parse().unwrap_or(0);
            match k {
                "Left" => img.left = n,
                "Top" => img.top = n,
                "Right" => img.right = n,
                "Bottom" => img.bottom = n,
                _ => {}
            }
        }
    }
}

fn decode_texture_bytes(bytes: &[u8], path: &str) -> Option<image::DynamicImage> {
    let lower = path.to_ascii_lowercase();
    let forced = if lower.ends_with(".tga") {
        Some(image::ImageFormat::Tga)
    } else if lower.ends_with(".bmp") {
        Some(image::ImageFormat::Bmp)
    } else if lower.ends_with(".png") {
        Some(image::ImageFormat::Png)
    } else if lower.ends_with(".jpg") || lower.ends_with(".jpeg") {
        Some(image::ImageFormat::Jpeg)
    } else {
        None
    };
    if let Some(fmt) = forced {
        if let Ok(img) = image::load_from_memory_with_format(bytes, fmt) {
            return Some(img);
        }
    }
    image::load_from_memory(bytes).ok()
}

/// Decode a cameo RGBA from game files; None if texture missing.
pub fn load_cameo_rgba(
    files: &GameFiles,
    images: &HashMap<String, MappedImage>,
    button_image: &str,
) -> Option<(usize, usize, Vec<u8>)> {
    let img = images.get(&button_image.to_ascii_lowercase())?;
    if img.texture.is_empty() {
        return None;
    }
    let tex_name = img.texture.replace('\\', "/");
    let base = tex_name.rsplit('/').next().unwrap_or(&tex_name);
    let langs = [
        "English", "German", "French", "Spanish", "Italian", "Korean", "Chinese", "Japanese",
        "Polish", "Russian", "Ukrainian", "Turkish",
    ];
    let mut candidates: Vec<String> = Vec::new();
    for lang in langs {
        candidates.push(format!("Data/{lang}/Art/Textures/{base}"));
        candidates.push(format!("Data/{lang}/Art/Textures/{tex_name}"));
    }
    candidates.push(format!("Art/Textures/{base}"));
    candidates.push(format!("Art/Textures/{tex_name}"));
    candidates.push(tex_name.clone());
    candidates.push(base.to_string());
    let mut bytes = None;
    for c in &candidates {
        if let Some(b) = files.read(c) {
            bytes = Some(b);
            break;
        }
    }
    let bytes = bytes?;
    // Generals TGAs are raw Type-2 (no footer/signature); image's sniff fails → force by extension.
    let dyn_img = decode_texture_bytes(&bytes, base)?;
    let rgba = dyn_img.to_rgba8();
    let tw = img.texture_width.max(rgba.width());
    let th = img.texture_height.max(rgba.height());
    let left = img.left.min(tw.saturating_sub(1));
    let top = img.top.min(th.saturating_sub(1));
    let right = img.right.max(left).min(tw.saturating_sub(1));
    let bottom = img.bottom.max(top).min(th.saturating_sub(1));
    let w = (right - left + 1) as usize;
    let h = (bottom - top + 1) as usize;
    let mut out = vec![0u8; w * h * 4];
    for y in 0..h {
        for x in 0..w {
            let px = rgba.get_pixel(left + x as u32, top + y as u32).0;
            let i = (y * w + x) * 4;
            out[i..i + 4].copy_from_slice(&px);
        }
    }
    Some((w, h, out))
}

/// Same stack as GameText.cpp: English CSF → Patch.str → optional translation .str.
/// Never load a non-English Generals.str alone (that produced German labels with missing INI: keys).
pub fn load_game_strings(files: &GameFiles, text_language: i32) -> HashMap<String, String> {
    let mut out = HashMap::new();
    for csf in [
        "Data/English/generals.csf",
        "Data/English/Generals.csf",
        "Data/english/generals.csf",
    ] {
        if let Some(bytes) = files.read(csf) {
            parse_csf(&bytes, &mut out);
            break;
        }
    }
    // English .str fallback when CSF is absent (rare loose installs).
    if out.is_empty() {
        if let Some(text) = files.text("Data/English/Generals.str") {
            parse_str_file(&text, &mut out);
        }
    }
    if let Some(text) = files.text("Data/Patch.str") {
        parse_str_file(&text, &mut out);
    }
    // Mod archives (e.g. ROTR `Data/Generals.str`) overlay English labels for their factions.
    if let Some(text) = files.text("Data/Generals.str") {
        parse_str_file(&text, &mut out);
    }
    let langs = [
        "English", "German", "French", "Russian", "Turkish", "Ukrainian",
    ];
    if let Some(lang) = langs.get(text_language as usize) {
        if !lang.eq_ignore_ascii_case("English") {
            let path = format!("Data/{lang}/Generals.str");
            if let Some(text) = files.text(&path) {
                parse_str_file(&text, &mut out);
            }
        }
    }
    out
}

/// GameTextManager::parseCSF — UTF-16LE units stored bitwise-inverted.
fn parse_csf(data: &[u8], out: &mut HashMap<String, String>) {
    const MAGIC: &[u8; 4] = b" FSC";
    const LABEL: &[u8; 4] = b" LBL";
    const STR: &[u8; 4] = b" RTS";
    const STR_WAVE: &[u8; 4] = b"WRTS";
    if data.len() < 24 || &data[0..4] != MAGIC {
        return;
    }
    let label_count = u32::from_le_bytes(data[8..12].try_into().unwrap_or([0; 4])) as usize;
    let mut offset = 24usize;
    for _ in 0..label_count {
        if offset + 12 > data.len() || &data[offset..offset + 4] != LABEL {
            break;
        }
        let string_count =
            u32::from_le_bytes(data[offset + 4..offset + 8].try_into().unwrap_or([0; 4])) as usize;
        let label_len =
            u32::from_le_bytes(data[offset + 8..offset + 12].try_into().unwrap_or([0; 4])) as usize;
        offset += 12;
        if offset + label_len > data.len() {
            break;
        }
        let label = String::from_utf8_lossy(&data[offset..offset + label_len]).into_owned();
        offset += label_len;
        let mut text = String::new();
        for string_index in 0..string_count {
            if offset + 8 > data.len() {
                return;
            }
            let id = &data[offset..offset + 4];
            let unit_count =
                u32::from_le_bytes(data[offset + 4..offset + 8].try_into().unwrap_or([0; 4]))
                    as usize;
            offset += 8;
            let byte_len = unit_count.saturating_mul(2);
            if offset + byte_len > data.len() {
                return;
            }
            if string_index == 0 {
                let mut units = Vec::with_capacity(unit_count);
                for chunk in data[offset..offset + byte_len].chunks_exact(2) {
                    let lo = !chunk[0];
                    let hi = !chunk[1];
                    units.push(u16::from_le_bytes([lo, hi]));
                }
                text = String::from_utf16_lossy(&units);
            }
            offset += byte_len;
            if id == STR_WAVE {
                if offset + 4 > data.len() {
                    return;
                }
                let wave_len =
                    u32::from_le_bytes(data[offset..offset + 4].try_into().unwrap_or([0; 4]))
                        as usize;
                offset += 4 + wave_len;
            } else if id != STR {
                return;
            }
        }
        if !label.is_empty() {
            out.insert(label.to_ascii_lowercase(), text);
        }
    }
}

fn parse_str_file(text: &str, out: &mut HashMap<String, String>) {
    let mut key: Option<String> = None;
    for raw in text.lines() {
        let line = raw.trim();
        if line.is_empty() || line.starts_with("//") {
            continue;
        }
        if line.eq_ignore_ascii_case("END") {
            key = None;
            continue;
        }
        if let Some(k) = key.take() {
            let value = line.trim_matches('"').to_string();
            out.insert(k.to_ascii_lowercase(), value);
            continue;
        }
        if line.contains(':') && !line.starts_with('"') {
            key = Some(line.to_string());
        }
    }
}

fn resolve_label(label: &str, strings: &HashMap<String, String>) -> Option<String> {
    if label.is_empty() {
        return None;
    }
    strings
        .get(&label.to_ascii_lowercase())
        .cloned()
        .or_else(|| Some(label.to_string()))
}

fn shown_text(text: &str) -> bool {
    if text.is_empty() || text.starts_with('<') {
        return false;
    }
    !text.starts_with("MISSING")
}

fn strip_ampersand(s: &str) -> String {
    s.chars().filter(|&c| c != '&').collect()
}

fn ampersand_hotkey(s: &str) -> Option<char> {
    let bytes = s.as_bytes();
    for i in 0..bytes.len() {
        if bytes[i] == b'&' && i + 1 < bytes.len() {
            let c = bytes[i + 1] as char;
            if c.is_ascii_alphanumeric() {
                return Some(c.to_ascii_uppercase());
            }
        }
    }
    None
}

fn prettify(id: &str) -> String {
    id.split('_')
        .filter(|p| !p.is_empty())
        .map(|p| {
            let mut c = p.chars();
            match c.next() {
                Some(f) => format!("{}{}", f.to_ascii_uppercase(), c.as_str().to_ascii_lowercase()),
                None => String::new(),
            }
        })
        .collect::<Vec<_>>()
        .join(" ")
}

struct Block {
    kind: String,
    name: String,
    fields: Vec<(String, String)>,
}

impl Block {
    fn field(&self, key: &str) -> String {
        let want = key.to_ascii_lowercase();
        self.fields
            .iter()
            .find(|(k, _)| k.to_ascii_lowercase() == want)
            .map(|(_, v)| v.clone())
            .unwrap_or_default()
    }
}

/// True when a line opens a nested INI block (must be paired with End).
/// Object art/modules use bare headers (`DefaultConditionState`),
/// `ReplaceModule ModuleTag_01`, module slots (`Draw`/`Behavior`/…), and
/// `ConditionState = DAMAGED`. Without counting those, the first nested End
/// closes the Object early and drops CommandSet/KindOf.
///
/// Multi-token lines without `=` (e.g. `Model ABPWRPLANT_A1`) are fields, not
/// block openers — treating them as openers desyncs depth on power plants and
/// other upgrade Draw blocks.
fn line_opens_nested(word: &str, line: &str) -> bool {
    if word.eq_ignore_ascii_case("end") {
        return false;
    }
    let w = word.to_ascii_lowercase();
    // AliasConditionState is a single-line directive (no End) — never an opener.
    if matches!(
        w.as_str(),
        "conditionstate"
            | "transitionstate"
            | "animationstate"
            | "defaultconditionstate"
            | "draw"
            | "behavior"
            | "body"
            | "clientupdate"
            | "replacemodule"
            | "addmodule"
    ) {
        return true;
    }
    // Bare single-token headers only (ArmorSet, Prerequisites, UnitSpecificSounds, …).
    if !line.contains('=') {
        return line.split_whitespace().count() == 1;
    }
    false
}

fn top_level_blocks(text: &str) -> Vec<Block> {
    let mut blocks = Vec::new();
    let mut open = false;
    let mut depth = 0i32;
    let mut block = Block {
        kind: String::new(),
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
            block = Block {
                kind: word.to_string(),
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
                block = Block {
                    kind: String::new(),
                    name: String::new(),
                    fields: Vec::new(),
                };
                open = false;
            } else {
                depth -= 1;
            }
        } else if line_opens_nested(word, line) {
            depth += 1;
        } else if depth == 0 {
            if let Some(eq) = line.find('=') {
                block.fields.push((
                    line[..eq].trim().to_string(),
                    line[eq + 1..].trim().to_string(),
                ));
            }
        }
    }
    blocks
}

fn merge_buttons(out: &mut HashMap<String, ButtonDef>, text: &str) {
    for block in top_level_blocks(text) {
        if !block.kind.eq_ignore_ascii_case("CommandButton") {
            continue;
        }
        let options = block.field("Options").to_ascii_uppercase();
        let def = ButtonDef {
            command: GuiCommand::from_ini(&block.field("Command")),
            object: block.field("Object"),
            text_label: block.field("TextLabel"),
            button_image: block.field("ButtonImage"),
            script_only: options.split_whitespace().any(|o| o == "SCRIPT_ONLY"),
        };
        out.insert(block.name.to_ascii_lowercase(), def);
    }
}

fn merge_sets(out: &mut HashMap<String, [Option<String>; BAR_SLOTS]>, text: &str) {
    for block in top_level_blocks(text) {
        if !block.kind.eq_ignore_ascii_case("CommandSet") {
            continue;
        }
        let mut slots: [Option<String>; BAR_SLOTS] = std::array::from_fn(|_| None);
        for (k, v) in &block.fields {
            if let Ok(n) = k.parse::<usize>() {
                if (1..=BAR_SLOTS).contains(&n) && !v.is_empty() {
                    slots[n - 1] = Some(v.clone());
                }
            }
        }
        // Later CommandSetReforged replaces whole set
        out.insert(block.name.to_ascii_lowercase(), slots);
    }
}

fn merge_objects(out: &mut HashMap<String, ObjectDef>, text: &str, _multifile: bool) {
    for block in top_level_blocks(text) {
        if !block.kind.eq_ignore_ascii_case("Object")
            && !block.kind.eq_ignore_ascii_case("ObjectReskin")
        {
            continue;
        }
        let key = block.name.to_ascii_lowercase();
        let kindof = block.field("KindOf").to_ascii_uppercase();
        let entry = out.entry(key).or_default();
        // Only apply fields present in this block so ObjectReskin / art-only
        // redefinitions do not wipe CommandSet from the base Object.
        let cs = block.field("CommandSet");
        if !cs.is_empty() {
            entry.command_set = cs;
        }
        let dn = block.field("DisplayName");
        if !dn.is_empty() {
            entry.display_name = dn;
        }
        if !kindof.is_empty() {
            entry.structure = kindof.split_whitespace().any(|k| k == "STRUCTURE");
        }
    }
}

fn merge_templates(out: &mut HashMap<String, TemplateDef>, text: &str) {
    for block in top_level_blocks(text) {
        if !block.kind.eq_ignore_ascii_case("PlayerTemplate") {
            continue;
        }
        let key = block.name.to_ascii_lowercase();
        let entry = out.entry(key).or_default();
        let dn = block.field("DisplayName");
        if !dn.is_empty() {
            entry.display_name = dn;
        }
        let playable = block.field("PlayableSide");
        if !playable.is_empty() {
            entry.playable = yes(&playable);
        }
        let obs = block.field("Observer");
        if !obs.is_empty() {
            entry.observer = yes(&obs);
        }
        // Side named Observer
        if block.field("Side").eq_ignore_ascii_case("Observer") {
            entry.observer = true;
        }
        let sb = block.field("StartingBuilding");
        if !sb.is_empty() {
            entry.starting_building = sb;
        }
        let su = block.field("StartingUnit0");
        if !su.is_empty() {
            entry.starting_unit0 = su;
        }
    }
}

fn yes(v: &str) -> bool {
    matches!(
        v.trim().to_ascii_lowercase().as_str(),
        "yes" | "true" | "1"
    )
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::game_files::GameFiles;

    #[test]
    fn find_bars_from_fixture() {
        let button_ini = r#"
CommandButton Command_ConstructAmericaBarracks
  Command = DOZER_CONSTRUCT
  Object = AmericaBarracks
  TextLabel = CONTROLBAR:Barracks
  ButtonImage = SABarracks
End
CommandButton Command_Sell
  Command = SELL
  TextLabel = CONTROLBAR:Sell
  ButtonImage = SNSell
End
"#;
        let set_ini = r#"
CommandSet AmericaDozerCommandSet
  1 = Command_ConstructAmericaBarracks
End
CommandSet AmericaBarracksCommandSet
 14 = Command_Sell
End
"#;
        let obj_ini = r#"
Object AmericaVehicleDozer
  KindOf = VEHICLE
  CommandSet = AmericaDozerCommandSet
  DisplayName = INI:Dozer
End
Object AmericaBarracks
  KindOf = STRUCTURE
  CommandSet = AmericaBarracksCommandSet
  DisplayName = INI:Barracks
End
Object AmericaCommandCenter
  KindOf = STRUCTURE
  CommandSet = AmericaDozerCommandSet
  DisplayName = INI:CC
End
"#;
        let pt_ini = r#"
PlayerTemplate FactionAmerica
  PlayableSide = Yes
  DisplayName = INI:FactionAmerica
  StartingBuilding = AmericaCommandCenter
  StartingUnit0 = AmericaVehicleDozer
End
"#;
        let mut buttons = HashMap::new();
        merge_buttons(&mut buttons, button_ini);
        let mut sets = HashMap::new();
        merge_sets(&mut sets, set_ini);
        let mut objects = HashMap::new();
        merge_objects(&mut objects, obj_ini, false);
        let mut templates = HashMap::new();
        merge_templates(&mut templates, pt_ini);
        let mut strings = HashMap::new();
        strings.insert("ini:factionamerica".into(), "USA".into());
        strings.insert("ini:barracks".into(), "Barracks".into());
        strings.insert("controlbar:sell".into(), "&Sell".into());
        let factions = find_bars(&templates, &objects, &sets, &buttons, &strings);
        assert_eq!(factions.len(), 1);
        assert_eq!(factions[0].name, "USA");
        assert!(factions[0].objects.iter().any(|o| o.name == "Barracks"));
        let barracks = factions[0]
            .objects
            .iter()
            .find(|o| o.name == "Barracks")
            .unwrap();
        let sell = barracks.slots[13].as_ref().unwrap();
        assert_eq!(sell.command, GuiCommand::Sell);
        let keys = ButtonKeyMap::new();
        let letter = bar_letter_for_slot(barracks, 13, &keys, HotkeyScheme::Classic, true, false);
        assert_eq!(letter, 'N');
        let letter_ra =
            bar_letter_for_slot(barracks, 13, &keys, HotkeyScheme::RedAlert, true, false);
        assert_eq!(letter_ra, 'L');
    }

    #[test]
    fn grid_keys() {
        assert_eq!(command_bar_grid_key(0, -1), 'Q');
        assert_eq!(command_bar_grid_key(1, -1), 'A');
        assert_eq!(command_bar_grid_key(2, -1), 'W');
        assert_eq!(command_bar_grid_key(0, 0), 'X');
    }

    #[test]
    fn parse_csf_reads_inverted_utf16() {
        // Minimal CSF: one label INI:Test → "Hi"
        let mut data = Vec::new();
        data.extend_from_slice(b" FSC");
        data.extend_from_slice(&0u32.to_le_bytes());
        data.extend_from_slice(&1u32.to_le_bytes()); // label count @ 8
        data.extend_from_slice(&0u32.to_le_bytes());
        data.extend_from_slice(&0u32.to_le_bytes());
        data.extend_from_slice(&0u32.to_le_bytes()); // header is 24 bytes
        data.extend_from_slice(b" LBL");
        data.extend_from_slice(&1u32.to_le_bytes()); // string count
        let label = b"INI:Test";
        data.extend_from_slice(&(label.len() as u32).to_le_bytes());
        data.extend_from_slice(label);
        data.extend_from_slice(b" RTS");
        let text: Vec<u16> = "Hi".encode_utf16().collect();
        data.extend_from_slice(&(text.len() as u32).to_le_bytes());
        for unit in text {
            let [lo, hi] = unit.to_le_bytes();
            data.push(!lo);
            data.push(!hi);
        }
        let mut out = HashMap::new();
        parse_csf(&data, &mut out);
        assert_eq!(out.get("ini:test").map(String::as_str), Some("Hi"));
    }

    #[test]
    fn object_command_set_survives_draw_condition_states() {
        let ini = r#"
Object TestCommandCenter
  Draw = W3DModelDraw ModuleTag_01
    DefaultConditionState
      Model = NBConYard
    End
    ConditionState = DAMAGED
      Model = NBConYard_D
    End
  End
  Behavior = CommandSetUpgrade ModuleTag_25
    CommandSet = TestCommandCenterCommandSetUpgrade
  End
  Behavior = RemoveUpgradeUpgrade ModuleTag_12
    UpgradeToRemove = Upgrade_Test ModuleTag_13
  End
  KindOf = PRELOAD STRUCTURE SELECTABLE COMMANDCENTER
  CommandSet = TestCommandCenterCommandSet
  DisplayName = INI:TestCC
End
Object TestFollower
  KindOf = STRUCTURE
  CommandSet = TestFollowerCommandSet
End
"#;
        let mut objects = HashMap::new();
        merge_objects(&mut objects, ini, false);
        let o = objects.get("testcommandcenter").expect("object");
        assert_eq!(o.command_set, "TestCommandCenterCommandSet");
        assert!(o.structure);
        assert_eq!(o.display_name, "INI:TestCC");
        let f = objects.get("testfollower").expect("follower not swallowed");
        assert_eq!(f.command_set, "TestFollowerCommandSet");
    }

    #[test]
    fn object_command_set_survives_model_without_equals() {
        // AmericaPowerPlant-style Draw: `Model Name` with no '=' must not open a block.
        let ini = r#"
Object TestPowerPlant
  Draw = W3DModelDraw ModuleTag_01
    ConditionState = NONE
      Model ABPWRPLANT_A1
    End
    ConditionState = POWER_PLANT_UPGRADING
      Model ABPWRPLANT_A1
      Animation = ABPWRPLANT_A1.ABPWRPLANT_A1
    End
  End
  KindOf = STRUCTURE SELECTABLE
  CommandSet = TestPowerPlantCommandSet
  DisplayName = CONTROLBAR:ConstructAmericaPowerPlant
End
Object TestAfterPowerPlant
  KindOf = STRUCTURE
  CommandSet = TestAfterCommandSet
End
"#;
        let mut objects = HashMap::new();
        merge_objects(&mut objects, ini, false);
        let o = objects.get("testpowerplant").expect("power plant");
        assert_eq!(o.command_set, "TestPowerPlantCommandSet");
        assert!(o.structure);
        let after = objects
            .get("testafterpowerplant")
            .expect("following object not swallowed");
        assert_eq!(after.command_set, "TestAfterCommandSet");
    }

    #[test]
    fn diagnose_cameo_sndozer_if_present() {
        let exe = Path::new(env!("CARGO_MANIFEST_DIR"))
            .join("..")
            .join("..")
            .join("GeneralsMD")
            .join("Run")
            .join("generals.exe");
        if !exe.is_file() {
            return;
        }
        let files = GameFiles::open(&exe);
        let mapped = load_mapped_images(&files);
        eprintln!("mapped_images={}", mapped.len());
        let paths = files.list_ini("Data/INI/MappedImages");
        eprintln!("mapped_ini_paths={}", paths.len());
        if let Some(p) = paths.first() {
            eprintln!("mapped_ini_sample={p}");
        }
        eprintln!("has_sndozer={}", mapped.contains_key("sndozer"));
        if let Some(img) = mapped.get("sndozer") {
            eprintln!(
                "sndozer texture={} {}x{} coords={},{},{},{}",
                img.texture,
                img.texture_width,
                img.texture_height,
                img.left,
                img.top,
                img.right,
                img.bottom
            );
            let base = img
                .texture
                .replace('\\', "/")
                .rsplit('/')
                .next()
                .unwrap_or("")
                .to_string();
            for c in [
                format!("Data/English/Art/Textures/{base}"),
                format!("Art/Textures/{base}"),
                base.clone(),
            ] {
                eprintln!("read {c} -> {:?}", files.read(&c).map(|b| b.len()));
            }
        }
        let rgba = load_cameo_rgba(&files, &mapped, "SNDozer");
        eprintln!(
            "cameo_rgba={}",
            rgba
                .as_ref()
                .map(|(w, h, v)| format!("{w}x{h} bytes={}", v.len()))
                .unwrap_or_else(|| "None".into())
        );
        assert!(
            rgba.is_some(),
            "SNDozer cameo should load from Run EnglishZH + MappedImages"
        );
        let (w, h, px) = rgba.unwrap();
        assert!(w > 8 && h > 8, "cameo crop too small {w}x{h}");
        assert_eq!(px.len(), w * h * 4);
    }

    #[test]
    fn diagnose_run_install_if_present() {
        let exe = Path::new(env!("CARGO_MANIFEST_DIR"))
            .join("..")
            .join("..")
            .join("GeneralsMD")
            .join("Run")
            .join("generals.exe");
        if !exe.is_file() {
            return;
        }
        let files = GameFiles::open(&exe);
        let mut buttons = HashMap::new();
        if let Some(text) = files.text("Data/INI/CommandButton.ini") {
            merge_buttons(&mut buttons, &text);
        }
        let mut sets = HashMap::new();
        if let Some(text) = files.text("Data/INI/CommandSet.ini") {
            merge_sets(&mut sets, &text);
        }
        let cat = CommandBarCatalog::load_with(&exe, &[] as &[&Path], 0);
        eprintln!(
            "factions={} first={} note={}",
            cat.factions.len(),
            cat.factions
                .first()
                .map(|f| f.name.as_str())
                .unwrap_or(""),
            cat.note
        );
        assert!(
            !cat.factions.is_empty(),
            "expected factions from Run install; note={}",
            cat.note
        );
        assert!(
            cat.factions.iter().any(|f| !f.objects.is_empty()),
            "expected at least one faction with command-bar objects"
        );
        // English CSF must win over loose Data/German/Generals.str when TextLanguage=0.
        for faction in &cat.factions {
            assert!(
                !faction.name.contains("INI:"),
                "unresolved label {}",
                faction.name
            );
            assert!(
                !faction.name.contains("Luftwaffen")
                    && !faction.name.contains("Infanterie")
                    && !faction.name.contains("Panzergeneral")
                    && !faction.name.contains("Atomgeneral"),
                "German label leaked with TextLanguage=English: {}",
                faction.name
            );
        }
        // Starting buildings for major sides must resolve CommandSet through Draw nesting.
        let files = GameFiles::open(&exe);
        let mut objects = HashMap::new();
        if let Some(text) = files.text("Data/INI/Default/Object.ini") {
            merge_objects(&mut objects, &text, false);
        }
        for path in files.list_ini("Data/INI/Object") {
            if let Some(text) = files.text(&path) {
                merge_objects(&mut objects, &text, false);
            }
        }
        for name in [
            "AmericaCommandCenter",
            "ChinaCommandCenter",
            "GLACommandCenter",
            // `Model Name` without '=' inside ConditionState used to desync depth.
            "AmericaPowerPlant",
            "ChinaPowerPlant",
        ] {
            let o = objects
                .get(&name.to_ascii_lowercase())
                .unwrap_or_else(|| panic!("missing object {name}"));
            assert!(
                !o.command_set.is_empty(),
                "{name} CommandSet empty (nested End parse bug?)"
            );
        }

        let usa = cat
            .factions
            .iter()
            .find(|f| {
                let n = f.name.to_ascii_lowercase();
                n.contains("america") || n.contains("united states") || n == "usa"
            })
            .expect("USA faction");
        let names: Vec<String> = usa
            .objects
            .iter()
            .map(|o| o.name.to_ascii_lowercase())
            .collect();
        eprintln!("usa_objects={}", names.join(", "));
        for needle in [
            "cold fusion",
            "barracks",
            "war factory",
            "air field",
            "supply",
            "strategy",
            "particle",
            "command center",
            "dozer",
        ] {
            assert!(
                names.iter().any(|n| n.contains(needle)),
                "USA object list missing '{needle}'; have {names:?}"
            );
        }
    }
}
