//! Import helpers for the GenLauncher-on-disk layout.

use anyhow::{bail, Context};
use std::fs;
use std::path::{Component, Path, PathBuf};
use std::time::{SystemTime, UNIX_EPOCH};
use zip::ZipArchive;

const DEFAULT_VERSION: &str = "Imported";

/// Imports a mod folder or zip archive into `Mods/<mod_name>/<version>/`.
///
/// `Patches`, `Addons`, and `Maps` at the import root are copied beside the
/// version directory, as expected by GenLauncher.
pub fn import_mod(
    source: impl AsRef<Path>,
    mods_root: impl AsRef<Path>,
    mod_name: &str,
    version: &str,
) -> anyhow::Result<PathBuf> {
    let (root, _temporary) = materialize_source(source.as_ref())?;
    let destination = mods_root.as_ref().join(mod_name);
    fs::create_dir_all(&destination)?;
    let version_destination = destination.join(version);
    fs::create_dir_all(&version_destination)?;
    copy_mod_root(&root, &destination, &version_destination)?;
    Ok(destination)
}

/// Imports a mod using the source name for both its mod name and version.
pub fn import_mod_auto(
    source: impl AsRef<Path>,
    mods_root: impl AsRef<Path>,
) -> anyhow::Result<PathBuf> {
    let source = source.as_ref();
    let name = source
        .file_stem()
        .or_else(|| source.file_name())
        .context("source has no usable name")?
        .to_string_lossy()
        .to_string();
    import_mod(source, mods_root, &name, DEFAULT_VERSION)
}

/// Imports a patch or addon into `Mods/<mod>/<kind>/<name>/<version>/`.
pub fn import_variant(
    source: impl AsRef<Path>,
    mods_root: impl AsRef<Path>,
    mod_name: &str,
    kind: &str,
    name: &str,
    version: &str,
) -> anyhow::Result<PathBuf> {
    if !matches!(kind.to_ascii_lowercase().as_str(), "patches" | "addons") {
        bail!("variant kind must be Patches or Addons");
    }
    let (root, _temporary) = materialize_source(source.as_ref())?;
    let destination = mods_root
        .as_ref()
        .join(mod_name)
        .join(kind)
        .join(name)
        .join(version);
    fs::create_dir_all(&destination)?;
    copy_tree_contents(&root, &destination)?;
    Ok(destination)
}

fn copy_mod_root(root: &Path, mod_destination: &Path, version_destination: &Path) -> anyhow::Result<()> {
    for entry in fs::read_dir(root)? {
        let entry = entry?;
        let path = entry.path();
        let name = entry.file_name();
        let target = mod_destination.join(&name);
        if path.is_dir() && matches!(name.to_string_lossy().to_ascii_lowercase().as_str(), "patches" | "addons" | "maps") {
            copy_tree(&path, &target)?;
        } else {
            copy_entry(&path, &version_destination.join(name))?;
        }
    }
    Ok(())
}

struct TemporaryDirectory(PathBuf);

impl Drop for TemporaryDirectory {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}

fn materialize_source(source: &Path) -> anyhow::Result<(PathBuf, Option<TemporaryDirectory>)> {
    if source.is_dir() {
        return Ok((source.to_path_buf(), None));
    }
    if source.extension().and_then(|e| e.to_str()).map(|e| e.eq_ignore_ascii_case("zip")) != Some(true) {
        bail!("source must be a folder or .zip archive");
    }
    let unique = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_nanos();
    let temporary_path = std::env::temp_dir().join(format!(
        "vanilla-reforge-mod-import-{}-{unique}",
        std::process::id()
    ));
    fs::create_dir_all(&temporary_path)?;
    let file = fs::File::open(source)?;
    let mut archive = ZipArchive::new(file)?;
    for index in 0..archive.len() {
        let mut item = archive.by_index(index)?;
        let relative = Path::new(item.name());
        if relative.components().any(|component| matches!(component, Component::ParentDir | Component::RootDir | Component::Prefix(_))) {
            bail!("archive contains an unsafe path");
        }
        let output = temporary_path.join(relative);
        if item.is_dir() {
            fs::create_dir_all(&output)?;
        } else {
            if let Some(parent) = output.parent() {
                fs::create_dir_all(parent)?;
            }
            let mut output_file = fs::File::create(output)?;
            std::io::copy(&mut item, &mut output_file)?;
        }
    }
    let root = single_directory_root(&temporary_path).unwrap_or_else(|| temporary_path.clone());
    Ok((root, Some(TemporaryDirectory(temporary_path))))
}

fn single_directory_root(root: &Path) -> Option<PathBuf> {
    let entries: Vec<_> = fs::read_dir(root).ok()?.filter_map(Result::ok).collect();
    if entries.len() != 1 || !entries[0].path().is_dir() {
        return None;
    }
    let name = entries[0].file_name().to_string_lossy().to_ascii_lowercase();
    (!matches!(name.as_str(), "patches" | "addons" | "maps")).then(|| entries[0].path())
}

fn copy_tree_contents(source: &Path, destination: &Path) -> anyhow::Result<()> {
    for entry in fs::read_dir(source)? {
        let entry = entry?;
        copy_entry(&entry.path(), &destination.join(entry.file_name()))?;
    }
    Ok(())
}

fn copy_tree(source: &Path, destination: &Path) -> anyhow::Result<()> {
    fs::create_dir_all(destination)?;
    copy_tree_contents(source, destination)
}

fn copy_entry(source: &Path, destination: &Path) -> anyhow::Result<()> {
    if source.is_dir() {
        copy_tree(source, destination)
    } else {
        if let Some(parent) = destination.parent() {
            fs::create_dir_all(parent)?;
        }
        fs::copy(source, destination)?;
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn imports_mod_and_reserved_roots() {
        let temp = tempfile::tempdir().unwrap();
        let source = temp.path().join("source");
        fs::create_dir_all(source.join("Patches").join("PatchA")).unwrap();
        fs::create_dir_all(source.join("Maps")).unwrap();
        fs::write(source.join("mod.gib"), b"mod").unwrap();
        fs::write(source.join("Patches").join("PatchA").join("patch.gib"), b"patch").unwrap();
        fs::write(source.join("Maps").join("map.bin"), b"map").unwrap();

        let mods = temp.path().join("Mods");
        import_mod(&source, &mods, "Example", "1.0").unwrap();
        assert!(mods.join("Example/1.0/mod.gib").is_file());
        assert!(mods.join("Example/Patches/PatchA/patch.gib").is_file());
        assert!(mods.join("Example/Maps/map.bin").is_file());
    }

    #[test]
    fn imports_variant_into_selected_mod() {
        let temp = tempfile::tempdir().unwrap();
        let source = temp.path().join("addon");
        fs::create_dir_all(&source).unwrap();
        fs::write(source.join("addon.gib"), b"addon").unwrap();
        let destination = import_variant(&source, temp.path().join("Mods"), "Example", "Addons", "UI", "2").unwrap();
        assert_eq!(destination, temp.path().join("Mods/Example/Addons/UI/2"));
        assert!(destination.join("addon.gib").is_file());
    }
}
