//! Game data beside `generals.exe`: loose `Data/` then `*.big`/`*.gib` (Patch* / mod overlays overwrite).

use crate::big_archive;
use std::collections::HashMap;
use std::fs;
use std::path::{Path, PathBuf};

#[derive(Clone)]
struct MemberLoc {
    big: PathBuf,
    offset: u32,
    size: u32,
}

/// Indexed game files under a Run / install directory, with optional mod overlays.
#[derive(Default)]
pub struct GameFiles {
    root: PathBuf,
    /// Extra roots (mod version / patches / addons). Later entries win for loose files.
    overlay_roots: Vec<PathBuf>,
    /// Lowercase portable path → archive member.
    members: HashMap<String, MemberLoc>,
}

impl GameFiles {
    #[cfg(test)]
    pub fn open(game_exe: &Path) -> Self {
        Self::open_with_overlays(game_exe, &[] as &[&Path])
    }

    pub fn open_with_overlays<P: AsRef<Path>>(game_exe: &Path, overlays: &[P]) -> Self {
        let root = game_exe
            .parent()
            .unwrap_or(Path::new("."))
            .to_path_buf();
        let mut files = Self {
            root: root.clone(),
            overlay_roots: overlays.iter().map(|p| p.as_ref().to_path_buf()).collect(),
            members: HashMap::new(),
        };
        files.index_archive_dir(&root, false);
        for overlay in &files.overlay_roots.clone() {
            files.index_archive_dir(overlay, true);
        }
        files
    }

    fn index_archive_dir(&mut self, dir: &Path, force_overwrite: bool) {
        let Ok(entries) = fs::read_dir(dir) else {
            return;
        };
        let mut archives: Vec<PathBuf> = entries
            .filter_map(|e| e.ok())
            .map(|e| e.path())
            .filter(|p| is_archive(p))
            .collect();
        archives.sort_by_key(|p| archive_sort_key(p));
        for archive in archives {
            let name = archive
                .file_name()
                .and_then(|n| n.to_str())
                .unwrap_or("")
                .to_ascii_lowercase();
            let overwrite = force_overwrite || name.starts_with("patch");
            self.index_big(&archive, overwrite);
        }
    }

    fn index_big(&mut self, big: &Path, overwrite: bool) {
        let Ok(mut file) = fs::File::open(big) else {
            return;
        };
        let Ok(index) = big_archive::read_index_public(&mut file) else {
            return;
        };
        for (path, offset, size) in index {
            let key = normalize_path(&path);
            if overwrite || !self.members.contains_key(&key) {
                self.members.insert(
                    key,
                    MemberLoc {
                        big: big.to_path_buf(),
                        offset,
                        size,
                    },
                );
            }
        }
    }

    pub fn read(&self, path: &str) -> Option<Vec<u8>> {
        let key = normalize_path(path);
        // Highest-priority overlay loose files first, then game root, then archives.
        for root in self.overlay_roots.iter().rev() {
            for loose in loose_candidates(root, &key) {
                if let Ok(bytes) = fs::read(&loose) {
                    return Some(bytes);
                }
            }
        }
        for loose in loose_candidates(&self.root, &key) {
            if let Ok(bytes) = fs::read(&loose) {
                return Some(bytes);
            }
        }
        let loc = self.members.get(&key)?;
        big_archive::read_at(&loc.big, loc.offset, loc.size)
    }

    pub fn text(&self, path: &str) -> Option<String> {
        let bytes = self.read(path)?;
        Some(String::from_utf8_lossy(&bytes).into_owned())
    }

    /// Every `*.ini` under a directory prefix (e.g. `Data/INI/Object`), portable `/` paths.
    pub fn list_ini(&self, directory: &str) -> Vec<String> {
        let prefix = normalize_path(directory).trim_end_matches('/').to_string() + "/";
        let mut found: HashMap<String, String> = HashMap::new();
        for key in self.members.keys() {
            if key.starts_with(&prefix) && key.ends_with(".ini") {
                found.insert(key.clone(), key.clone());
            }
        }
        let mut roots = vec![self.root.clone()];
        roots.extend(self.overlay_roots.iter().cloned());
        for root in roots {
            for base in [
                root.join(directory.replace('/', "\\")),
                root.join(directory),
            ] {
                if base.is_dir() {
                    if let Ok(walk) = walkdir_ini(&base) {
                        for path in walk {
                            if let Ok(rel) = path.strip_prefix(&base) {
                                let portable = format!(
                                    "{}/{}",
                                    directory.trim_end_matches('/'),
                                    rel.to_string_lossy().replace('\\', "/")
                                );
                                let key = normalize_path(&portable);
                                found.insert(key.clone(), key);
                            }
                        }
                    }
                }
            }
        }
        let mut out: Vec<String> = found.into_values().collect();
        out.sort_by(|a, b| {
            let a_sub = a[prefix.len()..].contains('/');
            let b_sub = b[prefix.len()..].contains('/');
            a_sub.cmp(&b_sub).then_with(|| a.cmp(b))
        });
        out
    }
}

fn is_archive(path: &Path) -> bool {
    path.extension()
        .and_then(|e| e.to_str())
        .is_some_and(|e| e.eq_ignore_ascii_case("big") || e.eq_ignore_ascii_case("gib"))
}

/// Lower bang-count first so `!!!` overlays win when indexed with overwrite.
fn archive_sort_key(path: &Path) -> (i32, String) {
    let name = path
        .file_name()
        .and_then(|n| n.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();
    let bangs = name.chars().take_while(|c| *c == '!').count() as i32;
    let patch = name.starts_with("patch");
    (if patch { 1000 } else { bangs }, name)
}

fn normalize_path(path: &str) -> String {
    path.replace('\\', "/").to_ascii_lowercase()
}

fn loose_candidates(root: &Path, key: &str) -> Vec<PathBuf> {
    let with_slash = key.replace('\\', "/");
    vec![
        root.join(with_slash.replace('/', "\\")),
        root.join(&with_slash),
    ]
}

fn walkdir_ini(root: &Path) -> std::io::Result<Vec<PathBuf>> {
    let mut out = Vec::new();
    fn walk(dir: &Path, out: &mut Vec<PathBuf>) -> std::io::Result<()> {
        for entry in fs::read_dir(dir)? {
            let entry = entry?;
            let path = entry.path();
            if path.is_dir() {
                walk(&path, out)?;
            } else if path
                .extension()
                .and_then(|e| e.to_str())
                .is_some_and(|e| e.eq_ignore_ascii_case("ini"))
            {
                out.push(path);
            }
        }
        Ok(())
    }
    walk(root, &mut out)?;
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;
    use tempfile::tempdir;

    #[test]
    fn prefers_loose_over_missing_archive() {
        let dir = tempdir().unwrap();
        let data = dir.path().join("Data").join("INI");
        fs::create_dir_all(&data).unwrap();
        let path = data.join("Hello.ini");
        fs::write(&path, b"hi").unwrap();
        let exe = dir.path().join("generals.exe");
        fs::write(&exe, b"").unwrap();
        let files = GameFiles::open(&exe);
        assert_eq!(files.text("Data/INI/Hello.ini").as_deref(), Some("hi"));
    }

    #[test]
    fn overlay_loose_wins_over_base() {
        let dir = tempdir().unwrap();
        let base_data = dir.path().join("Data").join("INI");
        fs::create_dir_all(&base_data).unwrap();
        fs::write(base_data.join("Hello.ini"), b"base").unwrap();
        let exe = dir.path().join("generals.exe");
        fs::write(&exe, b"").unwrap();

        let overlay = dir.path().join("mod");
        let overlay_data = overlay.join("Data").join("INI");
        fs::create_dir_all(&overlay_data).unwrap();
        fs::write(overlay_data.join("Hello.ini"), b"mod").unwrap();

        let files = GameFiles::open_with_overlays(&exe, &[overlay.as_path()]);
        assert_eq!(files.text("Data/INI/Hello.ini").as_deref(), Some("mod"));
    }
}
