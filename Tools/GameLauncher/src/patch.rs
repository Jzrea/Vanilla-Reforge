//! Detect and apply the Reforged payload into a Zero Hour game directory.

use anyhow::{bail, Context, Result};
use sha2::{Digest, Sha256};
use std::fs::{self, File};
use std::io::{BufReader, Read};
use std::path::{Path, PathBuf};

const UNINSTALL_DIR: &str = "ZHReforged-Uninstall";

const RUN_BINARIES: &[&str] = &[
    "generals.exe",
    "dx11shaders.shipped",
    "avcodec-62.dll",
    "avformat-62.dll",
    "avutil-60.dll",
    "swresample-6.dll",
    "swscale-9.dll",
];

/// Absolute source path + relative install path under the game directory.
#[derive(Debug, Clone)]
pub struct PayloadEntry {
    pub source: PathBuf,
    pub rel: PathBuf,
}

/// Resolve a staged `payload/` folder (beside the exe, else the crate `payload/`) when it has files.
pub fn staged_payload_dir() -> Option<PathBuf> {
    if let Ok(exe) = std::env::current_exe() {
        if let Some(parent) = exe.parent() {
            let beside = parent.join("payload");
            if dir_has_payload_files(&beside) {
                return Some(beside);
            }
        }
    }
    let crate_payload = Path::new(env!("CARGO_MANIFEST_DIR")).join("payload");
    if dir_has_payload_files(&crate_payload) {
        return Some(crate_payload);
    }
    None
}

fn dir_has_payload_files(dir: &Path) -> bool {
    list_payload_files(dir)
        .map(|f| !f.is_empty())
        .unwrap_or(false)
}

fn repo_root() -> PathBuf {
    let manifest = Path::new(env!("CARGO_MANIFEST_DIR"));
    manifest
        .parent()
        .and_then(|p| p.parent())
        .map(Path::to_path_buf)
        .unwrap_or_else(|| manifest.to_path_buf())
}

/// Collect install entries: staged `payload/` if non-empty, else GeneralsMD Code/Data + Run binaries.
pub fn collect_payload_entries() -> Result<Vec<PayloadEntry>> {
    if let Some(dir) = staged_payload_dir() {
        return entries_from_dir(&dir);
    }
    entries_from_generals_md()
}

fn entries_from_dir(payload: &Path) -> Result<Vec<PayloadEntry>> {
    let mut out = Vec::new();
    for rel in list_payload_files(payload)? {
        out.push(PayloadEntry {
            source: payload.join(&rel),
            rel,
        });
    }
    Ok(out)
}

fn entries_from_generals_md() -> Result<Vec<PayloadEntry>> {
    let root = repo_root();
    let data = root.join("GeneralsMD").join("Code").join("Data");
    let run = root.join("GeneralsMD").join("Run");
    if !data.is_dir() {
        bail!(
            "no staged payload/ and GeneralsMD data missing at {}",
            data.display()
        );
    }

    let mut out = Vec::new();
    add_tree(&data.join("INI"), Path::new("Data").join("INI"), &mut out)?;
    add_file(
        &data.join("Patch.str"),
        Path::new("Data").join("Patch.str"),
        &mut out,
    )?;
    add_tree(
        &data.join("Cursors"),
        Path::new("Data").join("Cursors"),
        &mut out,
    )?;
    add_tree(&data.join("Audio"), Path::new("Data").join("Audio"), &mut out)?;
    add_tree(
        &data.join("Scripts"),
        Path::new("Data").join("Scripts"),
        &mut out,
    )?;
    for lang in ["Turkish", "German", "Ukrainian", "Russian", "French"] {
        add_tree(&data.join(lang), Path::new("Data").join(lang), &mut out)?;
    }
    add_file(
        &data.join("Install_Final.bmp"),
        PathBuf::from("Install_Final.bmp"),
        &mut out,
    )?;
    add_tree(
        &data.join("Art").join("Textures"),
        Path::new("Art").join("Textures"),
        &mut out,
    )?;
    add_tree(
        &data.join("Art").join("W3D"),
        Path::new("Art").join("W3D"),
        &mut out,
    )?;
    add_tree(&data.join("Window"), PathBuf::from("Window"), &mut out)?;

    for name in RUN_BINARIES {
        add_file_if_exists(&run.join(name), Path::new(name), &mut out);
    }
    if run.is_dir() {
        for entry in fs::read_dir(&run).with_context(|| format!("read {}", run.display()))? {
            let entry = entry?;
            let path = entry.path();
            if !path.is_file() {
                continue;
            }
            let name = entry.file_name();
            let name_str = name.to_string_lossy();
            if name_str.starts_with("Reforged") && name_str.ends_with(".big") {
                out.push(PayloadEntry {
                    source: path,
                    rel: PathBuf::from(name_str.as_ref()),
                });
            }
        }
    }

    if out.is_empty() {
        bail!(
            "payload is empty; stage Tools/GameLauncher/payload or build GeneralsMD/Run"
        );
    }
    out.sort_by(|a, b| a.rel.cmp(&b.rel));
    Ok(out)
}

fn add_tree(src_dir: &Path, rel_root: PathBuf, out: &mut Vec<PayloadEntry>) -> Result<()> {
    if !src_dir.is_dir() {
        return Ok(());
    }
    let mut rels = Vec::new();
    walk_files(src_dir, src_dir, &mut rels)?;
    for rel in rels {
        out.push(PayloadEntry {
            source: src_dir.join(&rel),
            rel: rel_root.join(rel),
        });
    }
    Ok(())
}

fn add_file(src: &Path, rel: PathBuf, out: &mut Vec<PayloadEntry>) -> Result<()> {
    if !src.is_file() {
        bail!("missing payload source {}", src.display());
    }
    out.push(PayloadEntry {
        source: src.to_path_buf(),
        rel,
    });
    Ok(())
}

fn add_file_if_exists(src: &Path, rel: &Path, out: &mut Vec<PayloadEntry>) {
    if src.is_file() {
        out.push(PayloadEntry {
            source: src.to_path_buf(),
            rel: rel.to_path_buf(),
        });
    }
}

/// True when every payload entry exists under `game_dir` with matching size and SHA-256.
pub fn is_game_patched(game_dir: impl AsRef<Path>) -> bool {
    let Ok(entries) = collect_payload_entries() else {
        return false;
    };
    is_game_patched_entries(&entries, game_dir.as_ref())
}

#[cfg(test)]
pub fn is_game_patched_with(payload: impl AsRef<Path>, game_dir: impl AsRef<Path>) -> bool {
    let Ok(entries) = entries_from_dir(payload.as_ref()) else {
        return false;
    };
    is_game_patched_entries(&entries, game_dir.as_ref())
}

fn is_game_patched_entries(entries: &[PayloadEntry], game_dir: &Path) -> bool {
    if entries.is_empty() {
        return false;
    }
    for entry in entries {
        let dst = game_dir.join(&entry.rel);
        if !files_match(&entry.source, &dst) {
            return false;
        }
    }
    true
}

/// Copy every payload entry into `game_dir`, backing up replaced retail files once.
#[cfg(test)]
pub fn patch_game_dir(game_dir: impl AsRef<Path>) -> Result<()> {
    patch_game_dir_with_progress_phased(game_dir, |_, _, _| {}, |_, _, _| {})
}

/// Check which payload files differ, then copy only those.
/// `on_check` runs over every payload file; `on_update` runs only for copies.
pub fn patch_game_dir_with_progress_phased(
    game_dir: impl AsRef<Path>,
    on_check: impl FnMut(usize, usize, &Path),
    on_update: impl FnMut(usize, usize, &Path),
) -> Result<()> {
    let entries = collect_payload_entries()?;
    patch_game_dir_entries(&entries, game_dir.as_ref(), on_check, on_update)
}

#[cfg(test)]
pub fn patch_game_dir_with(payload: impl AsRef<Path>, game_dir: impl AsRef<Path>) -> Result<()> {
    let entries = entries_from_dir(payload.as_ref())?;
    if entries.is_empty() {
        bail!(
            "payload folder is empty ({}); stage GeneralsMD overlay and Run binaries there first",
            payload.as_ref().display()
        );
    }
    patch_game_dir_entries(&entries, game_dir.as_ref(), |_, _, _| {}, |_, _, _| {})
}

fn patch_game_dir_entries(
    entries: &[PayloadEntry],
    game_dir: &Path,
    mut on_check: impl FnMut(usize, usize, &Path),
    mut on_update: impl FnMut(usize, usize, &Path),
) -> Result<()> {
    if entries.is_empty() {
        bail!("payload is empty; stage Tools/GameLauncher/payload or build GeneralsMD");
    }
    if !game_dir.is_dir() {
        bail!("game directory does not exist: {}", game_dir.display());
    }

    // Only copy files that are missing or differ (size + SHA-256).
    let mut dirty: Vec<&PayloadEntry> = Vec::new();
    let check_total = entries.len();
    on_check(0, check_total, Path::new(""));
    for (index, entry) in entries.iter().enumerate() {
        let dst = game_dir.join(&entry.rel);
        if !files_match(&entry.source, &dst) {
            dirty.push(entry);
        }
        on_check(index + 1, check_total, &entry.rel);
    }

    let total = dirty.len();
    on_update(0, total, Path::new(""));
    if total == 0 {
        return Ok(());
    }

    for (index, entry) in dirty.iter().enumerate() {
        let dst = game_dir.join(&entry.rel);
        if dst.is_file() {
            backup_replaced(game_dir, &entry.rel)?;
        }
        if let Some(parent) = dst.parent() {
            fs::create_dir_all(parent)
                .with_context(|| format!("create {}", parent.display()))?;
        }
        fs::copy(&entry.source, &dst).with_context(|| {
            format!(
                "copy {} -> {}",
                entry.source.display(),
                dst.display()
            )
        })?;
        on_update(index + 1, total, &entry.rel);
    }
    Ok(())
}

fn backup_replaced(game_dir: &Path, rel: &Path) -> Result<()> {
    let src = game_dir.join(rel);
    let backup = game_dir.join(UNINSTALL_DIR).join(rel);
    if backup.is_file() {
        // Keep the first (retail) backup; do not overwrite with a later Reforged copy.
        return Ok(());
    }
    if let Some(parent) = backup.parent() {
        fs::create_dir_all(parent)
            .with_context(|| format!("create backup dir {}", parent.display()))?;
    }
    fs::copy(&src, &backup).with_context(|| {
        format!(
            "backup {} -> {}",
            src.display(),
            backup.display()
        )
    })?;
    Ok(())
}

fn files_match(a: &Path, b: &Path) -> bool {
    let Ok(meta_a) = fs::metadata(a) else {
        return false;
    };
    let Ok(meta_b) = fs::metadata(b) else {
        return false;
    };
    if meta_a.len() != meta_b.len() {
        return false;
    }
    match (file_sha256(a), file_sha256(b)) {
        (Ok(ha), Ok(hb)) => ha == hb,
        _ => false,
    }
}

fn file_sha256(path: &Path) -> Result<[u8; 32]> {
    let file = File::open(path).with_context(|| format!("open {}", path.display()))?;
    let mut reader = BufReader::new(file);
    let mut hasher = Sha256::new();
    let mut buf = [0u8; 64 * 1024];
    loop {
        let n = reader.read(&mut buf)?;
        if n == 0 {
            break;
        }
        hasher.update(&buf[..n]);
    }
    let digest = hasher.finalize();
    let mut out = [0u8; 32];
    out.copy_from_slice(&digest);
    Ok(out)
}

/// Relative paths of every regular file under `payload`, sorted, skipping README and dotfiles.
pub fn list_payload_files(payload: &Path) -> Result<Vec<PathBuf>> {
    if !payload.is_dir() {
        return Ok(Vec::new());
    }
    let mut out = Vec::new();
    walk_files(payload, payload, &mut out)?;
    out.sort();
    Ok(out)
}

fn walk_files(root: &Path, dir: &Path, out: &mut Vec<PathBuf>) -> Result<()> {
    for entry in fs::read_dir(dir).with_context(|| format!("read {}", dir.display()))? {
        let entry = entry?;
        let path = entry.path();
        let name = entry.file_name();
        let name_str = name.to_string_lossy();
        if name_str.starts_with('.') {
            continue;
        }
        if path.is_dir() {
            walk_files(root, &path, out)?;
            continue;
        }
        if !path.is_file() {
            continue;
        }
        // Keep README out of the install set so docs in payload/ do not count as game files.
        if name_str.eq_ignore_ascii_case("README.md") {
            continue;
        }
        let rel = path
            .strip_prefix(root)
            .with_context(|| format!("strip prefix {}", path.display()))?
            .to_path_buf();
        out.push(rel);
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Write;

    fn write_file(path: &Path, body: &[u8]) {
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent).unwrap();
        }
        let mut f = File::create(path).unwrap();
        f.write_all(body).unwrap();
    }

    #[test]
    fn empty_payload_is_not_patched() {
        let dir = tempfile::tempdir().unwrap();
        let payload = dir.path().join("payload");
        fs::create_dir_all(&payload).unwrap();
        write_file(&payload.join("README.md"), b"# docs\n");
        let game = dir.path().join("game");
        fs::create_dir_all(&game).unwrap();

        assert!(list_payload_files(&payload).unwrap().is_empty());
        assert!(!is_game_patched_with(&payload, &game));
    }

    #[test]
    fn mismatch_then_patch_matches() {
        let dir = tempfile::tempdir().unwrap();
        let payload = dir.path().join("payload");
        let game = dir.path().join("game");
        fs::create_dir_all(&payload).unwrap();
        fs::create_dir_all(&game).unwrap();

        write_file(&payload.join("generals.exe"), b"reforged-exe-v1");
        write_file(&payload.join("Data").join("Patch.str"), b"patch-bytes");
        write_file(&game.join("generals.exe"), b"retail-exe");
        write_file(&game.join("INIZH.big"), b"retail-data");

        assert!(!is_game_patched_with(&payload, &game));

        patch_game_dir_with(&payload, &game).unwrap();
        assert!(is_game_patched_with(&payload, &game));
        assert!(game.join(UNINSTALL_DIR).join("generals.exe").is_file());
        let bak = fs::read(game.join(UNINSTALL_DIR).join("generals.exe")).unwrap();
        assert_eq!(bak, b"retail-exe");

        // Second patch must not overwrite the first (retail) backup.
        write_file(&payload.join("generals.exe"), b"reforged-exe-v2");
        assert!(!is_game_patched_with(&payload, &game));
        patch_game_dir_with(&payload, &game).unwrap();
        assert!(is_game_patched_with(&payload, &game));
        let bak2 = fs::read(game.join(UNINSTALL_DIR).join("generals.exe")).unwrap();
        assert_eq!(bak2, b"retail-exe");
    }

    #[test]
    fn matching_files_report_match() {
        let dir = tempfile::tempdir().unwrap();
        let a = dir.path().join("a.bin");
        let b = dir.path().join("b.bin");
        write_file(&a, b"same-content");
        write_file(&b, b"same-content");
        assert!(files_match(&a, &b));
        write_file(&b, b"other");
        assert!(!files_match(&a, &b));
    }

    #[test]
    fn generals_md_fallback_collects_entries() {
        let entries = collect_payload_entries().expect("collect GeneralsMD or staged payload");
        assert!(
            !entries.is_empty(),
            "expected GeneralsMD fallback entries when payload/ is empty"
        );
        assert!(
            entries.iter().any(|e| e.rel == Path::new("Install_Final.bmp")),
            "missing Install_Final.bmp"
        );
        assert!(
            entries
                .iter()
                .any(|e| e.rel == Path::new("Data").join("Patch.str")),
            "missing Data/Patch.str"
        );
    }

    #[test]
    fn patch_entries_into_temp_game_dir() {
        let entries = collect_payload_entries().expect("collect");
        // Use a tiny subset so the test stays fast.
        let subset: Vec<PayloadEntry> = entries
            .into_iter()
            .filter(|e| {
                e.rel == Path::new("Data").join("Patch.str")
                    || e.rel == Path::new("Install_Final.bmp")
            })
            .collect();
        assert_eq!(subset.len(), 2);

        let dir = tempfile::tempdir().unwrap();
        let game = dir.path().join("game");
        fs::create_dir_all(&game).unwrap();
        write_file(&game.join("Install_Final.bmp"), b"old-splash");

        let mut last_update = (0usize, 0usize);
        patch_game_dir_entries(
            &subset,
            &game,
            |_, _, _| {},
            |done, total, _| {
                last_update = (done, total);
            },
        )
        .unwrap();
        // Dirty copies: Install_Final.bmp differed; Patch.str was new.
        assert_eq!(last_update, (2, 2));
        assert!(is_game_patched_entries(&subset, &game));
        assert!(game.join(UNINSTALL_DIR).join("Install_Final.bmp").is_file());
        let bak = fs::read(game.join(UNINSTALL_DIR).join("Install_Final.bmp")).unwrap();
        assert_eq!(bak, b"old-splash");

        // Second run: nothing dirty — update phase reports (0, 0).
        let mut last_update = (999usize, 999usize);
        patch_game_dir_entries(
            &subset,
            &game,
            |_, _, _| {},
            |done, total, _| {
                last_update = (done, total);
            },
        )
        .unwrap();
        assert_eq!(last_update, (0, 0));
        assert!(is_game_patched_entries(&subset, &game));
    }

    /// End-to-end: public `patch_game_dir` with GeneralsMD fallback into a fake retail folder.
    #[test]
    fn public_patch_game_dir_applies_fallback_payload() {
        let entries = collect_payload_entries().expect("collect");
        assert!(!entries.is_empty());

        let dir = tempfile::tempdir().unwrap();
        let game = dir.path().join("zh");
        fs::create_dir_all(&game).unwrap();
        write_file(&game.join("INIZH.big"), b"retail-archive");
        write_file(&game.join("Install_Final.bmp"), b"retail-splash");

        patch_game_dir(&game).expect("patch_game_dir should copy GeneralsMD fallback");
        assert!(
            is_game_patched(&game),
            "game dir should match payload after patch"
        );
        assert_eq!(
            fs::read(game.join(UNINSTALL_DIR).join("Install_Final.bmp")).unwrap(),
            b"retail-splash"
        );
        assert!(game.join("generals.exe").is_file() || !RUN_BINARIES.contains(&"generals.exe"));
        assert!(game.join("Data").join("Patch.str").is_file());
    }
}
