//! Download + install GenLauncher catalog entries into Mods/.

use crate::catalog::{self, CatalogEntry, CatalogKind, ModificationManifest};
use anyhow::{anyhow, bail, Context, Result};
use s3::creds::Credentials;
use s3::region::Region;
use s3::Bucket;
use std::fs::{self, File};
use std::io::{Read, Write};
use std::path::{Component, Path, PathBuf};
use std::process::Command;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::{SystemTime, UNIX_EPOCH};
use zip::ZipArchive;

/// Same public MinIO fallback GenLauncher embeds in `S3StorageHandler`.
const GEN_INSAVE_PKEY: &str = "S58TYR9ISEZV8PBP8QG1";
const GEN_INSAVE_SKEY: &str = "b2RU1oqVU5toJRnb4gODrXX8sBSgoLcHRX6qPWxj";

/// `(status message, optional fraction 0.0..=1.0)`. `None` = indeterminate.
pub type ProgressFn = Box<dyn FnMut(&str, Option<f32>) + Send>;

#[derive(Debug, Clone)]
pub struct InstallRequest {
    pub entry: CatalogEntry,
    pub kind: CatalogKind,
    /// Disk mod folder for patches/addons (selected mod). Unused for Mods.
    pub parent_mod: Option<String>,
    pub mods_root: PathBuf,
}

/// GenLauncher OneDrive / Dropbox link rewriting.
pub fn parse_download_link(link: &str) -> String {
    let mut link = link.trim().to_string();
    if link.contains("www.dropbox.com") {
        link = link.replace("?dl=0", "?dl=1");
    }
    if link.contains("https://onedrive.live.com") {
        link = handle_onedrive_link(&link);
    }
    link
}

fn handle_onedrive_link(link: &str) -> String {
    if link.contains("embed") {
        return link.replace("embed", "download");
    }
    let stripped = link.replacen("https://onedrive.live.com/?", "", 1);
    let parts: Vec<&str> = stripped.split('&').collect();
    let cid = parts
        .iter()
        .find(|t| t.starts_with("cid="))
        .map(|t| t.trim_start_matches("cid="))
        .unwrap_or("");
    let auth_key = parts
        .iter()
        .find(|t| t.starts_with("authkey="))
        .map(|t| t.trim_start_matches("authkey="))
        .unwrap_or("");
    let resid = parts
        .iter()
        .find(|t| t.starts_with("id=") && !t.starts_with("cid="))
        .map(|t| t.trim_start_matches("id="))
        .unwrap_or("");
    format!("https://onedrive.live.com/download?cid={cid}&resid={resid}&authkey={auth_key}")
}

fn uses_s3(manifest: &ModificationManifest) -> bool {
    !manifest.s3_host_link.trim().is_empty() && !manifest.s3_folder_name.trim().is_empty()
}

fn destination_dir(req: &InstallRequest) -> Result<PathBuf> {
    let name = req.entry.manifest.name.trim();
    let version = req.entry.manifest.version.trim();
    if name.is_empty() {
        bail!("catalog entry has empty Name");
    }
    let version = if version.is_empty() { "Imported" } else { version };

    let path = match req.kind {
        CatalogKind::Mods => req.mods_root.join(name).join(version),
        CatalogKind::Patches | CatalogKind::Addons => {
            let parent = req
                .parent_mod
                .as_deref()
                .map(str::trim)
                .filter(|s| !s.is_empty())
                .ok_or_else(|| anyhow!("parent mod required for patch/addon install"))?;
            let kind_folder = match req.kind {
                CatalogKind::Patches => "Patches",
                CatalogKind::Addons => "Addons",
                CatalogKind::Mods => unreachable!(),
            };
            req.mods_root
                .join(parent)
                .join(kind_folder)
                .join(name)
                .join(version)
        }
    };
    Ok(path)
}

fn check_cancel(cancel: &AtomicBool) -> Result<()> {
    if cancel.load(Ordering::Relaxed) {
        bail!("download canceled");
    }
    Ok(())
}

fn http_client() -> Result<reqwest::blocking::Client> {
    reqwest::blocking::Client::builder()
        .timeout(std::time::Duration::from_secs(300))
        .user_agent("CnCGeneralsZH-Reforged-GameLauncher/0.1")
        .redirect(reqwest::redirect::Policy::limited(16))
        .build()
        .context("build download HTTP client")
}

/// Install a catalog entry into `Mods/`. Returns the destination folder.
pub fn install_catalog_entry(
    req: &InstallRequest,
    cancel: &Arc<AtomicBool>,
    mut progress: ProgressFn,
) -> Result<PathBuf> {
    let dest = destination_dir(req)?;
    check_cancel(cancel)?;

    let temp_dest = temp_sibling(&dest)?;
    if temp_dest.exists() {
        fs::remove_dir_all(&temp_dest).ok();
    }
    fs::create_dir_all(&temp_dest)?;

    let result = if uses_s3(&req.entry.manifest) {
        progress("Downloading via S3…", Some(0.0));
        download_s3(&req.entry.manifest, &temp_dest, cancel, &mut progress)
    } else {
        progress("Downloading archive…", Some(0.0));
        download_http_archive(&req.entry.manifest, &temp_dest, cancel, &mut progress)
    };

    if let Err(err) = result {
        let _ = fs::remove_dir_all(&temp_dest);
        return Err(err);
    }

    check_cancel(cancel)?;
    progress("Finalizing…", Some(0.98));
    rename_big_files_to_gib(&temp_dest)?;

    if dest.exists() {
        fs::remove_dir_all(&dest)
            .with_context(|| format!("remove existing {}", dest.display()))?;
    }
    if let Some(parent) = dest.parent() {
        fs::create_dir_all(parent)?;
    }
    fs::rename(&temp_dest, &dest)
        .with_context(|| format!("move {} → {}", temp_dest.display(), dest.display()))?;

    // Persist catalog manifest for offline banner URL + ColorsInformation theming.
    if let Err(err) = catalog::write_installed_manifest(&dest, &req.entry.manifest) {
        progress(
            &format!("Installed, but could not write GenLauncherData.yaml: {err}"),
            Some(0.99),
        );
    }

    Ok(dest)
}

fn temp_sibling(dest: &Path) -> Result<PathBuf> {
    let unique = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_nanos();
    let name = dest
        .file_name()
        .map(|s| s.to_string_lossy().to_string())
        .unwrap_or_else(|| "mod".to_string());
    let parent = dest
        .parent()
        .map(Path::to_path_buf)
        .unwrap_or_else(|| PathBuf::from("."));
    Ok(parent.join(format!("{name}.GLTC-{unique}")))
}

fn s3_credentials(manifest: &ModificationManifest) -> Result<Credentials> {
    let key = if manifest.s3_host_public_key.trim().is_empty() {
        GEN_INSAVE_PKEY
    } else {
        manifest.s3_host_public_key.trim()
    };
    let secret = if manifest.s3_host_secret_key.trim().is_empty() {
        GEN_INSAVE_SKEY
    } else {
        manifest.s3_host_secret_key.trim()
    };
    Credentials::new(Some(key), Some(secret), None, None, None).context("S3 credentials")
}

fn s3_bucket(manifest: &ModificationManifest) -> Result<Bucket> {
    let host = manifest.s3_host_link.trim();
    let bucket_name = manifest.s3_bucket_name.trim();
    if bucket_name.is_empty() {
        bail!("S3 bucket name is empty");
    }
    let endpoint = if host.starts_with("http://") || host.starts_with("https://") {
        host.to_string()
    } else {
        format!("http://{host}")
    };
    let region = Region::Custom {
        region: "us-east-1".to_owned(),
        endpoint,
    };
    let credentials = s3_credentials(manifest)?;
    let mut bucket =
        Bucket::new(bucket_name, region, credentials).context("create S3 bucket client")?;
    bucket.set_path_style();
    Ok(*bucket)
}

fn download_s3(
    manifest: &ModificationManifest,
    dest: &Path,
    cancel: &AtomicBool,
    progress: &mut ProgressFn,
) -> Result<()> {
    let bucket = s3_bucket(manifest)?;
    let folder = manifest.s3_folder_name.trim().trim_matches('/');
    let prefix = if folder.is_empty() {
        String::new()
    } else {
        format!("{folder}/")
    };

    progress(&format!("Listing S3 objects under {prefix}…"), Some(0.0));
    let listed = bucket
        .list(prefix.clone(), None)
        .with_context(|| format!("list S3 prefix {prefix}"))?;

    let mut keys = Vec::new();
    for page in listed {
        for object in page.contents {
            let key = object.key;
            if key.ends_with('/') {
                continue;
            }
            keys.push(key);
        }
    }
    if keys.is_empty() {
        bail!("S3 folder has no files");
    }

    let total = keys.len();
    let client = http_client()?;

    for (index, key) in keys.iter().enumerate() {
        check_cancel(cancel)?;
        let relative = key
            .strip_prefix(&prefix)
            .unwrap_or(key.as_str())
            .replace('\\', "/");
        if relative.is_empty() {
            continue;
        }
        let frac = index as f32 / total as f32;
        progress(
            &format!("S3 file {}/{}: {relative}", index + 1, total),
            Some(frac.clamp(0.0, 0.97)),
        );

        // GenLauncher public HTTPS URL (host without port).
        let host_no_port = manifest
            .s3_host_link
            .trim()
            .trim_start_matches("http://")
            .trim_start_matches("https://")
            .split(':')
            .next()
            .unwrap_or("");
        let public_url = format!(
            "https://{host_no_port}/{}/{folder}/{relative}",
            manifest.s3_bucket_name.trim(),
        );

        let bytes: Vec<u8> = match client.get(&public_url).send() {
            Ok(resp) if resp.status().is_success() => {
                resp.bytes().context("read S3 HTTP body")?.to_vec()
            }
            _ => {
                // Fall back to authenticated MinIO get.
                let response = bucket
                    .get_object(key)
                    .with_context(|| format!("S3 get {key}"))?;
                if response.status_code() >= 400 {
                    bail!("S3 get {key} failed with status {}", response.status_code());
                }
                response.bytes().to_vec()
            }
        };

        let out_path = safe_join(dest, &relative)?;
        if let Some(parent) = out_path.parent() {
            fs::create_dir_all(parent)?;
        }
        fs::write(&out_path, &bytes)
            .with_context(|| format!("write {}", out_path.display()))?;
    }
    progress("S3 download complete", Some(0.97));
    Ok(())
}

fn download_http_archive(
    manifest: &ModificationManifest,
    dest: &Path,
    cancel: &AtomicBool,
    progress: &mut ProgressFn,
) -> Result<()> {
    let link = manifest.simple_download_link.trim();
    if link.is_empty() {
        bail!("no S3 folder and no SimpleDownloadLink");
    }
    let url = parse_download_link(link);
    let client = http_client()?;
    check_cancel(cancel)?;
    progress(&format!("GET {url}"), Some(0.0));

    let mut response = client
        .get(&url)
        .send()
        .with_context(|| format!("download {url}"))?
        .error_for_status()
        .with_context(|| format!("HTTP error downloading {url}"))?;

    let total_size = response.content_length();
    let file_name = response
        .headers()
        .get(reqwest::header::CONTENT_DISPOSITION)
        .and_then(|v| v.to_str().ok())
        .and_then(filename_from_content_disposition)
        .or_else(|| {
            response
                .url()
                .path_segments()
                .and_then(|mut s| s.next_back())
                .map(|s| s.to_string())
        })
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| "download.bin".to_string());

    let archive_path = dest.join(&file_name);
    {
        let mut file = File::create(&archive_path)
            .with_context(|| format!("create {}", archive_path.display()))?;
        let mut buffer = [0u8; 64 * 1024];
        let mut downloaded: u64 = 0;
        let mut last_report = 0u64;
        loop {
            check_cancel(cancel)?;
            let read = response.read(&mut buffer).context("read download stream")?;
            if read == 0 {
                break;
            }
            file.write_all(&buffer[..read])?;
            downloaded += read as u64;
            // Throttle UI updates ~every 256 KiB.
            if downloaded - last_report >= 256 * 1024 || total_size == Some(downloaded) {
                last_report = downloaded;
                let frac = total_size.map(|total| {
                    if total == 0 {
                        0.0
                    } else {
                        (downloaded as f32 / total as f32 * 0.9).clamp(0.0, 0.9)
                    }
                });
                let msg = match total_size {
                    Some(total) => format!(
                        "Downloading {file_name} ({:.1} / {:.1} MB)",
                        downloaded as f64 / 1_048_576.0,
                        total as f64 / 1_048_576.0
                    ),
                    None => format!(
                        "Downloading {file_name} ({:.1} MB)",
                        downloaded as f64 / 1_048_576.0
                    ),
                };
                progress(&msg, frac);
            }
        }
    }

    let ext = Path::new(&file_name)
        .extension()
        .and_then(|e| e.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();

    match ext.as_str() {
        "zip" | "rar" | "7z" => {
            progress(&format!("Extracting {file_name}…"), Some(0.92));
            extract_archive(&archive_path, dest, &ext)?;
            let _ = fs::remove_file(&archive_path);
            progress("Extract complete", Some(0.97));
        }
        _ => {
            progress("Downloaded single file (no extract)", Some(0.97));
        }
    }
    Ok(())
}

fn filename_from_content_disposition(header: &str) -> Option<String> {
    // filename="foo.zip" or filename*=UTF-8''foo.zip
    if let Some(idx) = header.find("filename*=") {
        let rest = &header[idx + "filename*=".len()..];
        let value = rest.split(';').next()?.trim();
        if let Some(encoded) = value.split("''").nth(1) {
            return Some(encoded.trim_matches('"').to_string());
        }
    }
    if let Some(idx) = header.find("filename=") {
        let rest = &header[idx + "filename=".len()..];
        let value = rest.split(';').next()?.trim();
        return Some(value.trim_matches('"').to_string());
    }
    None
}

fn extract_archive(archive: &Path, dest: &Path, ext: &str) -> Result<()> {
    match ext {
        "zip" => extract_zip(archive, dest),
        "rar" | "7z" => extract_with_7z(archive, dest),
        _ => bail!("unsupported archive type .{ext}"),
    }
}

fn extract_zip(archive: &Path, dest: &Path) -> Result<()> {
    let file = File::open(archive).with_context(|| format!("open {}", archive.display()))?;
    let mut zip = ZipArchive::new(file).context("open zip")?;
    for index in 0..zip.len() {
        let mut item = zip.by_index(index)?;
        let relative = match item.enclosed_name() {
            Some(path) => path.to_path_buf(),
            None => bail!("zip entry has unsafe path"),
        };
        let out = dest.join(&relative);
        if item.is_dir() {
            fs::create_dir_all(&out)?;
        } else {
            if let Some(parent) = out.parent() {
                fs::create_dir_all(parent)?;
            }
            let mut output = File::create(&out)?;
            std::io::copy(&mut item, &mut output)?;
        }
    }
    flatten_single_root(dest)?;
    Ok(())
}

fn extract_with_7z(archive: &Path, dest: &Path) -> Result<()> {
    let seven = find_7z().ok_or_else(|| {
        anyhow!(
            "need 7-Zip (7z.exe) on PATH to extract {}",
            archive
                .extension()
                .and_then(|e| e.to_str())
                .unwrap_or("archive")
        )
    })?;
    let status = Command::new(&seven)
        .args([
            "x",
            "-y",
            &format!("-o{}", dest.display()),
            &archive.display().to_string(),
        ])
        .status()
        .with_context(|| format!("run {}", seven.display()))?;
    if !status.success() {
        bail!("7-Zip extract failed with {status}");
    }
    flatten_single_root(dest)?;
    Ok(())
}

fn find_7z() -> Option<PathBuf> {
    let candidates = [
        "7z.exe",
        "7za.exe",
        r"C:\Program Files\7-Zip\7z.exe",
        r"C:\Program Files (x86)\7-Zip\7z.exe",
    ];
    for candidate in candidates {
        let path = PathBuf::from(candidate);
        if path.is_file() {
            return Some(path);
        }
        // PATH lookup
        if !candidate.contains('\\') && !candidate.contains('/') {
            if let Ok(output) = Command::new("where").arg(candidate).output() {
                if output.status.success() {
                    if let Some(line) = String::from_utf8_lossy(&output.stdout).lines().next() {
                        let p = PathBuf::from(line.trim());
                        if p.is_file() {
                            return Some(p);
                        }
                    }
                }
            }
        }
    }
    None
}

fn flatten_single_root(dest: &Path) -> Result<()> {
    let entries: Vec<_> = fs::read_dir(dest)?
        .filter_map(Result::ok)
        .filter(|e| {
            let name = e.file_name().to_string_lossy().to_ascii_lowercase();
            // Keep the downloaded archive out of the count if still present.
            !matches!(
                Path::new(&name)
                    .extension()
                    .and_then(|x| x.to_str())
                    .unwrap_or(""),
                "zip" | "rar" | "7z"
            )
        })
        .collect();
    if entries.len() != 1 || !entries[0].path().is_dir() {
        return Ok(());
    }
    let name = entries[0].file_name().to_string_lossy().to_ascii_lowercase();
    if matches!(name.as_str(), "patches" | "addons" | "maps") {
        return Ok(());
    }
    let inner = entries[0].path();
    let staging = dest.join(".flatten-tmp");
    if staging.exists() {
        fs::remove_dir_all(&staging)?;
    }
    fs::rename(&inner, &staging)?;
    for entry in fs::read_dir(&staging)? {
        let entry = entry?;
        let target = dest.join(entry.file_name());
        fs::rename(entry.path(), target)?;
    }
    fs::remove_dir_all(&staging)?;
    Ok(())
}

fn rename_big_files_to_gib(root: &Path) -> Result<()> {
    fn walk(dir: &Path) -> Result<()> {
        for entry in fs::read_dir(dir)? {
            let entry = entry?;
            let path = entry.path();
            if path.is_dir() {
                walk(&path)?;
            } else if path
                .extension()
                .and_then(|e| e.to_str())
                .map(|e| e.eq_ignore_ascii_case("big"))
                == Some(true)
            {
                let gib = path.with_extension("gib");
                if gib.exists() {
                    fs::remove_file(&gib)?;
                }
                fs::rename(&path, &gib)?;
            }
        }
        Ok(())
    }
    walk(root)
}

fn safe_join(base: &Path, relative: &str) -> Result<PathBuf> {
    let relative = relative.replace('\\', "/");
    let path = Path::new(&relative);
    if path.components().any(|c| {
        matches!(
            c,
            Component::ParentDir | Component::RootDir | Component::Prefix(_)
        )
    }) {
        bail!("unsafe relative path {relative}");
    }
    Ok(base.join(path))
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::catalog::ModificationManifest;

    #[test]
    fn rewrites_dropbox_and_onedrive_embed() {
        assert_eq!(
            parse_download_link("https://www.dropbox.com/s/abc/file.zip?dl=0"),
            "https://www.dropbox.com/s/abc/file.zip?dl=1"
        );
        assert_eq!(
            parse_download_link(
                "https://onedrive.live.com/embed?cid=ABC&resid=ABC%211&authkey=KEY"
            ),
            "https://onedrive.live.com/download?cid=ABC&resid=ABC%211&authkey=KEY"
        );
    }

    #[test]
    fn destination_for_mod_and_variant() {
        let manifest = ModificationManifest {
            name: "Hanpatch".into(),
            version: "32.1".into(),
            s3_host_link: "gen.insave.ovh:9000".into(),
            s3_bucket_name: "rotr".into(),
            s3_folder_name: "hanpatch".into(),
            dependence_name: "Rise of the Reds".into(),
            ..ModificationManifest::default()
        };
        let entry = CatalogEntry {
            manifest: manifest.clone(),
            source_url: "https://example.com".into(),
        };
        let mod_req = InstallRequest {
            entry: CatalogEntry {
                manifest: ModificationManifest {
                    name: "Rise of the Reds".into(),
                    version: "1.87".into(),
                    ..manifest.clone()
                },
                source_url: entry.source_url.clone(),
            },
            kind: CatalogKind::Mods,
            parent_mod: None,
            mods_root: PathBuf::from("Mods"),
        };
        assert_eq!(
            destination_dir(&mod_req).unwrap(),
            PathBuf::from("Mods/Rise of the Reds/1.87")
        );

        let patch_req = InstallRequest {
            entry,
            kind: CatalogKind::Patches,
            parent_mod: Some("Rise of the Reds".into()),
            mods_root: PathBuf::from("Mods"),
        };
        assert_eq!(
            destination_dir(&patch_req).unwrap(),
            PathBuf::from("Mods/Rise of the Reds/Patches/Hanpatch/32.1")
        );
    }

    #[test]
    fn uses_s3_when_host_and_folder_set() {
        let mut m = ModificationManifest {
            name: "X".into(),
            version: "1".into(),
            simple_download_link: "https://example.com/x.zip".into(),
            s3_host_link: "gen.insave.ovh:9000".into(),
            s3_bucket_name: "rotr".into(),
            s3_folder_name: "files".into(),
            ..ModificationManifest::default()
        };
        assert!(uses_s3(&m));
        m.s3_folder_name.clear();
        assert!(!uses_s3(&m));
    }
}
