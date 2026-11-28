use anyhow::Context;
use std::fs;
use std::path::{Path, PathBuf};

#[derive(Debug, Clone)]
pub struct VersionEntry {
    pub name: String,
    pub path: PathBuf,
}

#[derive(Debug, Clone)]
pub struct VariantEntry {
    pub name: String,
    pub version: String,
    pub path: PathBuf,
}

impl VariantEntry {
    pub fn id(&self) -> String {
        self.path.to_string_lossy().to_string()
    }
}

#[derive(Debug, Clone)]
pub struct ModEntry {
    pub name: String,
    pub path: PathBuf,
    pub versions: Vec<VersionEntry>,
    pub patches: Vec<VariantEntry>,
    pub addons: Vec<VariantEntry>,
}

pub fn scan_glm_library(glm_root: &Path) -> anyhow::Result<Vec<ModEntry>> {
    let mut mods = Vec::new();
    for entry in fs::read_dir(glm_root).with_context(|| format!("cannot read {}", glm_root.display()))? {
        let entry = entry?;
        let mod_path = entry.path();
        if !mod_path.is_dir() {
            continue;
        }

        let mod_name = entry.file_name().to_string_lossy().to_string();
        let versions = scan_versions(&mod_path)?;
        let patches = scan_variants(&mod_path.join("Patches"))?;
        let addons = scan_variants(&mod_path.join("Addons"))?;

        if !versions.is_empty() || !patches.is_empty() || !addons.is_empty() {
            mods.push(ModEntry {
                name: mod_name,
                path: mod_path,
                versions,
                patches,
                addons,
            });
        }
    }

    mods.sort_by(|a, b| a.name.to_lowercase().cmp(&b.name.to_lowercase()));
    Ok(mods)
}

fn scan_versions(mod_path: &Path) -> anyhow::Result<Vec<VersionEntry>> {
    let mut versions = Vec::new();
    for entry in fs::read_dir(mod_path)? {
        let entry = entry?;
        let child = entry.path();
        if !child.is_dir() {
            continue;
        }

        let name = entry.file_name().to_string_lossy().to_string();
        if name.eq_ignore_ascii_case("Patches")
            || name.eq_ignore_ascii_case("Addons")
            || name.eq_ignore_ascii_case("Maps")
        {
            continue;
        }

        if has_archive_file(&child)? || child.is_dir() {
            versions.push(VersionEntry { name, path: child });
        }
    }

    versions.sort_by(|a, b| a.name.to_lowercase().cmp(&b.name.to_lowercase()));
    Ok(versions)
}

fn scan_variants(root: &Path) -> anyhow::Result<Vec<VariantEntry>> {
    let mut out = Vec::new();
    if !root.is_dir() {
        return Ok(out);
    }

    for name_dir in fs::read_dir(root)? {
        let name_dir = name_dir?;
        let name_path = name_dir.path();
        if !name_path.is_dir() {
            continue;
        }
        let variant_name = name_dir.file_name().to_string_lossy().to_string();

        for version_dir in fs::read_dir(&name_path)? {
            let version_dir = version_dir?;
            let version_path = version_dir.path();
            if !version_path.is_dir() {
                continue;
            }

            out.push(VariantEntry {
                name: variant_name.clone(),
                version: version_dir.file_name().to_string_lossy().to_string(),
                path: version_path,
            });
        }
    }

    out.sort_by(|a, b| {
        a.name
            .to_lowercase()
            .cmp(&b.name.to_lowercase())
            .then_with(|| a.version.to_lowercase().cmp(&b.version.to_lowercase()))
    });
    Ok(out)
}

fn has_archive_file(path: &Path) -> anyhow::Result<bool> {
    for entry in fs::read_dir(path)? {
        let entry = entry?;
        let ext = entry
            .path()
            .extension()
            .and_then(|e| e.to_str())
            .map(|e| e.to_ascii_lowercase());
        if matches!(ext.as_deref(), Some("gib") | Some("big")) {
            return Ok(true);
        }
    }
    Ok(false)
}

#[cfg(test)]
mod tests {
    use super::scan_glm_library;
    use std::fs;
    use tempfile::tempdir;

    #[test]
    fn scans_genlauncher_layout() {
        let temp = tempdir().expect("tempdir");
        let glm = temp.path().join("GLM");
        let rotr = glm.join("Rise of the Reds");
        fs::create_dir_all(rotr.join("1.87 Public Build 2.0")).expect("version folder");
        fs::create_dir_all(rotr.join("Patches").join("Hanpatch").join("32.1")).expect("patch folder");
        fs::create_dir_all(rotr.join("Addons").join("Controlbar Pro 18 Button").join("v1"))
            .expect("addon folder");
        fs::write(
            rotr.join("1.87 Public Build 2.0").join("ROTR.gib"),
            b"fake gib",
        )
        .expect("write gib");

        let mods = scan_glm_library(&glm).expect("scan");
        let rotr = mods.into_iter().find(|m| m.name == "Rise of the Reds").expect("rotr");

        assert_eq!(rotr.versions.len(), 1);
        assert_eq!(rotr.versions[0].name, "1.87 Public Build 2.0");
        assert_eq!(rotr.patches.len(), 1);
        assert_eq!(rotr.patches[0].name, "Hanpatch");
        assert_eq!(rotr.patches[0].version, "32.1");
        assert_eq!(rotr.addons.len(), 1);
        assert_eq!(rotr.addons[0].name, "Controlbar Pro 18 Button");
        assert_eq!(rotr.addons[0].version, "v1");
    }

    #[test]
    fn skips_reserved_version_folder_names() {
        let temp = tempdir().expect("tempdir");
        let glm = temp.path().join("GLM");
        let rotr = glm.join("Sample Mod");
        fs::create_dir_all(rotr.join("1.0 Release")).expect("version");
        fs::create_dir_all(rotr.join("Maps")).expect("maps");
        fs::create_dir_all(rotr.join("Patches")).expect("patches");
        fs::create_dir_all(rotr.join("Addons")).expect("addons");
        fs::write(rotr.join("1.0 Release").join("mod.gib"), b"gib").expect("gib");

        let mods = scan_glm_library(&glm).expect("scan");
        let entry = mods.into_iter().find(|m| m.name == "Sample Mod").expect("mod");

        assert_eq!(entry.versions.len(), 1);
        assert_eq!(entry.versions[0].name, "1.0 Release");
    }
}
