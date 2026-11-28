//! Mirrors `TheGraphicsQualityAnchors` + `TheGraphicsQualityTable` from OptionsCatalog.cpp
//! so the launcher expands Detail presets like in-game Options.

use crate::options_ini::OptionsIni;

pub const ANCHOR_LOW: i32 = 0;
pub const ANCHOR_MEDIUM: i32 = 4;
pub const ANCHOR_HIGH: i32 = 7;
pub const ANCHOR_ULTRA: i32 = 10;

pub const GRAPHICS_QUALITY_STEPS: i32 = 11;

pub const CLASSIC_CUSTOM_ONLY_KEYS: &[&str] = &[
    "MaxParticleCount",
    "TextureReduction",
    "UseShadowVolumes",
    "UseShadowDecals",
    "UseLightMap",
    "ShowSoftWaterEdge",
    "ExtraAnimations",
    "TreeSway",
    "DynamicLOD",
    "HeatEffects",
    "ShowTrees",
];

#[derive(Clone, Copy)]
enum ValueTransform {
    Bool,
    Int,
    TextureReduction,
    DynamicLod,
    ExtraAnimations,
}

#[derive(Clone, Copy)]
struct QualityRow {
    ini_key: &'static str,
    transform: ValueTransform,
    values: [i32; 11],
}

// step arrays copied from GeneralsMD/Code/GameEngine/Source/Common/OptionsCatalog.cpp
const QUALITY_TABLE: &[QualityRow] = &[
    QualityRow {
        ini_key: "LightingStyle",
        transform: ValueTransform::Int,
        values: [0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "UseLightMap",
        transform: ValueTransform::Bool,
        values: [0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "ShowSoftWaterEdge",
        transform: ValueTransform::Bool,
        values: [0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "UseCloudMap",
        transform: ValueTransform::Bool,
        values: [0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "ExtraAnimations",
        transform: ValueTransform::ExtraAnimations,
        values: [0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "HeatEffects",
        transform: ValueTransform::Bool,
        values: [0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "TreeSway",
        transform: ValueTransform::Bool,
        values: [0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "UseShadowDecals",
        transform: ValueTransform::Bool,
        values: [0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "ShadowsForProjectiles",
        transform: ValueTransform::Bool,
        values: [0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "DebrisTrails",
        transform: ValueTransform::Bool,
        values: [0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "SmokeFireLighting",
        transform: ValueTransform::Bool,
        values: [0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "TeamGlow",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "WaterFoam",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "CloudStyle",
        transform: ValueTransform::Int,
        values: [0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "ParticleBounce",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "UseShadowVolumesForSkins",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "VolumetricSmokeShadows",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "MSAA",
        transform: ValueTransform::Int,
        values: [0, 0, 0, 0, 0, 1, 1, 2, 2, 3, 3],
    },
    QualityRow {
        ini_key: "DynamicLOD",
        transform: ValueTransform::DynamicLod,
        values: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1],
    },
    QualityRow {
        ini_key: "InternalHdr",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1],
    },
    QualityRow {
        ini_key: "HemiAmbient",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1],
    },
    QualityRow {
        ini_key: "StructureCollapse",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1],
    },
    QualityRow {
        ini_key: "GroundFoliage",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1],
    },
    QualityRow {
        ini_key: "TextureFilter",
        transform: ValueTransform::Int,
        values: [0, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2],
    },
    QualityRow {
        ini_key: "Bloom",
        transform: ValueTransform::Int,
        values: [0, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2],
    },
    QualityRow {
        ini_key: "Anisotropy",
        transform: ValueTransform::Int,
        values: [2, 4, 8, 16, 16, 16, 16, 16, 16, 16, 16],
    },
    QualityRow {
        ini_key: "ShadowsForParticles",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "FullDetailAtDistance",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1],
    },
    QualityRow {
        ini_key: "TextureReduction",
        transform: ValueTransform::TextureReduction,
        values: [1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2],
    },
    QualityRow {
        ini_key: "ShadowsForProps",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "WaterSplashes",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1],
    },
    QualityRow {
        ini_key: "Atmosphere",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1],
    },
    QualityRow {
        ini_key: "ShadowQuality",
        transform: ValueTransform::Int,
        values: [0, 0, 0, 0, 0, 0, 1, 1, 1, 2, 2],
    },
    QualityRow {
        ini_key: "HeatHaze",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1],
    },
    QualityRow {
        ini_key: "AmbientOcclusion",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1],
    },
    QualityRow {
        ini_key: "MapLight",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1],
    },
    QualityRow {
        ini_key: "SunShafts",
        transform: ValueTransform::Int,
        values: [0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 2],
    },
    QualityRow {
        ini_key: "Firelight",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1],
    },
    QualityRow {
        ini_key: "GroundMarks",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1],
    },
    QualityRow {
        ini_key: "Weather",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1],
    },
    QualityRow {
        ini_key: "Smoke",
        transform: ValueTransform::Int,
        values: [0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1],
    },
    QualityRow {
        ini_key: "MaxParticleCount",
        transform: ValueTransform::Int,
        values: [500, 1000, 1500, 1500, 1500, 2000, 2500, 3000, 3500, 4000, 5000],
    },
    QualityRow {
        ini_key: "UseShadowVolumes",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "WaterReflectionEnabled",
        transform: ValueTransform::Bool,
        values: [0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "WaterRefractionQuality",
        transform: ValueTransform::Int,
        values: [2, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0],
    },
    QualityRow {
        ini_key: "WaterFftResolution",
        transform: ValueTransform::Int,
        values: [0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1],
    },
    QualityRow {
        ini_key: "WaterReflectionDetail",
        transform: ValueTransform::Int,
        values: [0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1],
    },
];

fn clamp_step(step: i32) -> usize {
    step.clamp(0, GRAPHICS_QUALITY_STEPS - 1) as usize
}

fn write_row(ini: &mut OptionsIni, row: &QualityRow, step: i32, only_missing: bool) {
    if only_missing && ini.get_string(row.ini_key).is_some() {
        return;
    }
    let idx = clamp_step(step);
    let raw = row.values[idx];
    match row.transform {
        ValueTransform::Bool => ini.set_bool(row.ini_key, raw != 0),
        ValueTransform::Int => ini.set_i32(row.ini_key, raw),
        ValueTransform::TextureReduction => ini.set_i32(row.ini_key, 2 - raw),
        ValueTransform::DynamicLod => ini.set_bool(row.ini_key, raw == 0),
        ValueTransform::ExtraAnimations => ini.set_bool(row.ini_key, raw != 0),
    }
}

/// Named preset → anchor step (Low=0, Medium=4, High=7, Ultra=10).
pub fn preset_step(lod_name: &str) -> Option<i32> {
    match lod_name.trim().to_ascii_lowercase().as_str() {
        "ultra" => Some(ANCHOR_ULTRA),
        "high" => Some(ANCHOR_HIGH),
        "medium" => Some(ANCHOR_MEDIUM),
        "low" => Some(ANCHOR_LOW),
        _ => None,
    }
}

pub fn detail_preset_for_step(step: i32) -> Option<&'static str> {
    match step {
        ANCHOR_ULTRA => Some("Ultra"),
        ANCHOR_HIGH => Some("High"),
        ANCHOR_MEDIUM => Some("Medium"),
        ANCHOR_LOW => Some("Low"),
        _ => None,
    }
}

pub fn step_for_ini(ini: &OptionsIni) -> i32 {
    if let Some(lod) = ini.get_string("StaticGameLOD") {
        if let Some(step) = preset_step(&lod) {
            return step;
        }
    }
    ini.get_i32("GraphicsQuality")
        .unwrap_or(ANCHOR_HIGH)
        .clamp(0, GRAPHICS_QUALITY_STEPS - 1)
}

pub fn is_named_preset(ini: &OptionsIni) -> bool {
    ini.get_string("StaticGameLOD")
        .and_then(|s| preset_step(&s))
        .is_some()
}

pub fn is_classic_custom_only_key(key: &str) -> bool {
    CLASSIC_CUSTOM_ONLY_KEYS
        .iter()
        .any(|k| k.eq_ignore_ascii_case(key))
}

pub fn is_quality_driven_key(key: &str) -> bool {
    QUALITY_TABLE
        .iter()
        .any(|row| row.ini_key.eq_ignore_ascii_case(key))
}

fn fix_particle_floor(ini: &mut OptionsIni) {
    let bad = ini
        .get_i32("MaxParticleCount")
        .map(|v| v < 100)
        .unwrap_or(true);
    if bad {
        let step = step_for_ini(ini);
        let idx = clamp_step(step);
        let particle = QUALITY_TABLE
            .iter()
            .find(|r| r.ini_key == "MaxParticleCount")
            .map(|r| r.values[idx])
            .unwrap_or(500)
            .max(100);
        ini.set_i32("MaxParticleCount", particle);
    }
}

/// If `only_missing`, fill keys that have no line in the ini (Custom expand).
pub fn apply_quality_step(ini: &mut OptionsIni, step: i32, only_missing: bool) {
    let step = step.clamp(0, GRAPHICS_QUALITY_STEPS - 1);
    ini.set_i32("GraphicsQuality", step);
    for row in QUALITY_TABLE {
        write_row(ini, row, step, only_missing);
    }
    fix_particle_floor(ini);
}

/// Display expansion: named presets get the full step; Custom only back-fills missing keys.
pub fn expand_for_display(ini: &mut OptionsIni) {
    if is_named_preset(ini) {
        let step = step_for_ini(ini);
        apply_quality_step(ini, step, false);
    } else {
        let step = ini
            .get_i32("GraphicsQuality")
            .unwrap_or(ANCHOR_HIGH)
            .clamp(0, GRAPHICS_QUALITY_STEPS - 1);
        apply_quality_step(ini, step, true);
    }
    fix_particle_floor(ini);
}

pub fn mark_custom_if_quality_touched(ini: &mut OptionsIni, key: &str) {
    if key.eq_ignore_ascii_case("StaticGameLOD") || key.eq_ignore_ascii_case("GraphicsQuality") {
        return;
    }
    if !is_named_preset(ini) {
        return;
    }
    if is_quality_driven_key(key) || is_classic_custom_only_key(key) {
        ini.set_string("StaticGameLOD", "Custom");
    }
}

/// First-run / reset defaults: High preset with table step 7 (not SETTINGS_DEFAULTS shadows/particles).
pub fn apply_high_preset_defaults(ini: &mut OptionsIni) {
    ini.set_string("StaticGameLOD", "High");
    apply_quality_step(ini, ANCHOR_HIGH, false);
}

/// Before save: named presets omit classic Custom-only keys (Accept parity).
pub fn clean_ini_for_save(ini: &mut OptionsIni) {
    if !is_named_preset(ini) {
        return;
    }
    for key in CLASSIC_CUSTOM_ONLY_KEYS {
        ini.remove_key(key);
    }
    if let Some(lod) = ini.get_string("StaticGameLOD") {
        if let Some(step) = preset_step(&lod) {
            ini.set_i32("GraphicsQuality", step);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::options_ini::OptionsIni;
    use std::fs;

    #[test]
    fn high_expands_particles_to_3000() {
        let mut ini = OptionsIni::default();
        ini.set_string("StaticGameLOD", "High");
        expand_for_display(&mut ini);
        assert_eq!(ini.get_i32("MaxParticleCount"), Some(3000));
    }

    #[test]
    fn ultra_expands_particles_to_5000() {
        let mut ini = OptionsIni::default();
        ini.set_string("StaticGameLOD", "Ultra");
        expand_for_display(&mut ini);
        assert_eq!(ini.get_i32("MaxParticleCount"), Some(5000));
    }

    #[test]
    fn custom_keeps_existing_particles() {
        let mut ini = OptionsIni::default();
        ini.set_string("StaticGameLOD", "Custom");
        ini.set_i32("MaxParticleCount", 2000);
        expand_for_display(&mut ini);
        assert_eq!(ini.get_i32("MaxParticleCount"), Some(2000));
    }

    #[test]
    fn change_particle_while_high_becomes_custom() {
        let mut ini = OptionsIni::default();
        ini.set_string("StaticGameLOD", "High");
        expand_for_display(&mut ini);
        ini.set_i32("MaxParticleCount", 2500);
        mark_custom_if_quality_touched(&mut ini, "MaxParticleCount");
        assert_eq!(ini.get_string("StaticGameLOD").as_deref(), Some("Custom"));
    }

    #[test]
    fn save_high_does_not_persist_max_particle_count_zero() {
        let mut ini = OptionsIni::default();
        ini.set_string("StaticGameLOD", "High");
        ini.set_i32("GraphicsQuality", ANCHOR_HIGH);
        ini.set_i32("MaxParticleCount", 0);
        clean_ini_for_save(&mut ini);
        assert!(!ini.has_key("MaxParticleCount"));

        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("Options.ini");
        ini.save_to(&path).unwrap();
        let raw = fs::read_to_string(&path).unwrap();
        assert!(!raw.to_ascii_lowercase().contains("maxparticlecount"));
    }
}