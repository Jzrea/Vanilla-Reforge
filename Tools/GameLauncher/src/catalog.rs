//! GenLauncher remote catalog (ReposModificationDataZH3).

use anyhow::{anyhow, Context, Result};
use serde::{Deserialize, Serialize};
use std::fs;
use std::path::Path;
use std::time::Duration;

pub const ZH_CATALOG_URL: &str =
    "https://raw.githubusercontent.com/p0ls3r/GenLauncherModsData/master/ReposModificationDataZH3.yaml";

/// Sidecar written next to an installed catalog version so banners/theme survive offline.
pub const INSTALLED_MANIFEST_NAME: &str = "GenLauncherData.yaml";

const HTTP_TIMEOUT: Duration = Duration::from_secs(60);

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CatalogKind {
    Mods,
    Patches,
    Addons,
}

#[derive(Debug, Deserialize)]
struct RootCatalog {
    #[serde(default, rename = "modDatas")]
    mod_datas: Vec<RootModEntry>,
}

#[derive(Debug, Deserialize)]
struct RootModEntry {
    #[serde(default, rename = "ModName")]
    mod_name: String,
    #[serde(default, rename = "ModLink")]
    mod_link: String,
    #[serde(default, rename = "ModPatches")]
    mod_patches: Vec<String>,
    #[serde(default, rename = "ModAddons")]
    mod_addons: Vec<String>,
}

/// GenLauncher per-mod palette + optional background art (ColorsInformation).
#[derive(Debug, Clone, Default, Deserialize, Serialize, PartialEq, Eq)]
pub struct ColorsInformation {
    #[serde(default, rename = "GenLauncherBorderColor")]
    pub border_color: String,
    #[serde(default, rename = "GenLauncherInactiveBorder")]
    pub inactive_border: String,
    #[serde(default, rename = "GenLauncherInactiveBorder2")]
    pub inactive_border2: String,
    #[serde(default, rename = "GenLauncherActiveColor")]
    pub active_color: String,
    #[serde(default, rename = "GenLauncherDarkFillColor")]
    pub dark_fill_color: String,
    #[serde(default, rename = "GenLauncherDarkBackGround")]
    pub dark_background: String,
    #[serde(default, rename = "GenLauncherLightBackGround")]
    pub light_background: String,
    #[serde(default, rename = "GenLauncherDefaultTextColor")]
    pub default_text_color: String,
    #[serde(default, rename = "GenLauncherDownloadTextColor")]
    pub download_text_color: String,
    #[serde(default, rename = "GenLauncherListBoxSelectionColor2")]
    pub list_selection_color2: String,
    #[serde(default, rename = "GenLauncherListBoxSelectionColor1")]
    pub list_selection_color1: String,
    #[serde(default, rename = "GenLauncherButtonSelectionColor")]
    pub button_selection_color: String,
    #[serde(default, rename = "GenLauncherBackgroundImageLink")]
    pub background_image_link: String,
}

#[derive(Debug, Clone, Default, Deserialize, Serialize)]
pub struct ModificationManifest {
    #[serde(default, rename = "Name")]
    pub name: String,
    #[serde(default, rename = "Version")]
    pub version: String,
    #[serde(default, rename = "ModificationType")]
    pub modification_type: String,
    #[serde(default, rename = "SimpleDownloadLink")]
    pub simple_download_link: String,
    #[serde(default, rename = "S3HostLink")]
    pub s3_host_link: String,
    #[serde(default, rename = "S3BucketName")]
    pub s3_bucket_name: String,
    #[serde(default, rename = "S3FolderName")]
    pub s3_folder_name: String,
    #[serde(default, rename = "S3HostPublicKey")]
    pub s3_host_public_key: String,
    #[serde(default, rename = "S3HostSecretKey")]
    pub s3_host_secret_key: String,
    #[serde(default, rename = "DependenceName")]
    #[allow(dead_code)]
    pub dependence_name: String,
    #[serde(default, rename = "Deprecated")]
    pub deprecated: bool,
    /// Card / tile banner URL (imgur PNG/JPG). Used by GenLauncher as UIImage.
    #[serde(default, rename = "UIImageSourceLink")]
    pub ui_image_source_link: String,
    #[serde(default, rename = "DiscordLink")]
    pub discord_link: String,
    #[serde(default, rename = "ModDBLink")]
    pub moddb_link: String,
    #[serde(default, rename = "NewsLink")]
    pub news_link: String,
    #[serde(default, rename = "SupportLink")]
    pub support_link: String,
    #[serde(default, rename = "NetworkInfo")]
    pub network_info: String,
    #[serde(default, rename = "ColorsInformation")]
    pub colors_information: Option<ColorsInformation>,
}

#[derive(Debug, Clone)]
pub struct CatalogEntry {
    pub manifest: ModificationManifest,
    #[allow(dead_code)]
    pub source_url: String,
}

impl CatalogEntry {
    pub fn label(&self) -> String {
        let name = self.manifest.name.trim();
        let version = self.manifest.version.trim();
        if version.is_empty() {
            name.to_string()
        } else {
            format!("{name}  ·  {version}")
        }
    }
}

impl ModificationManifest {
    pub fn ui_image_url(&self) -> Option<&str> {
        let link = self.ui_image_source_link.trim();
        if link.is_empty() {
            None
        } else {
            Some(link)
        }
    }

    pub fn background_image_url(&self) -> Option<&str> {
        self.colors_information
            .as_ref()
            .map(|c| c.background_image_link.trim())
            .filter(|s| !s.is_empty())
    }
}

/// Persist catalog manifest beside an installed version folder.
pub fn write_installed_manifest(version_dir: &Path, manifest: &ModificationManifest) -> Result<()> {
    let path = version_dir.join(INSTALLED_MANIFEST_NAME);
    let yaml = serde_yaml::to_string(manifest).context("serialize GenLauncherData.yaml")?;
    fs::write(&path, yaml).with_context(|| format!("write {}", path.display()))?;
    Ok(())
}

/// Load sidecar written at install time (if present).
pub fn load_installed_manifest(version_dir: &Path) -> Option<ModificationManifest> {
    let path = version_dir.join(INSTALLED_MANIFEST_NAME);
    let text = fs::read_to_string(path).ok()?;
    serde_yaml::from_str(&text).ok()
}

/// Case-insensitive, trims whitespace — GenLauncher catalog casing drifts.
pub fn names_equal(a: &str, b: &str) -> bool {
    a.trim().eq_ignore_ascii_case(b.trim())
}

fn http_client() -> Result<reqwest::blocking::Client> {
    reqwest::blocking::Client::builder()
        .timeout(HTTP_TIMEOUT)
        .user_agent("CnCGeneralsZH-Reforged-GameLauncher/0.1")
        .build()
        .context("build HTTP client")
}

fn fetch_text(client: &reqwest::blocking::Client, url: &str) -> Result<String> {
    let response = client
        .get(url)
        .send()
        .with_context(|| format!("GET {url}"))?
        .error_for_status()
        .with_context(|| format!("HTTP error for {url}"))?;
    response.text().with_context(|| format!("read body {url}"))
}

fn parse_manifest(yaml: &str, source_url: &str) -> Result<ModificationManifest> {
    serde_yaml::from_str(yaml).with_context(|| format!("parse manifest {source_url}"))
}

fn fetch_manifest(
    client: &reqwest::blocking::Client,
    url: &str,
) -> Result<ModificationManifest> {
    let text = fetch_text(client, url)?;
    parse_manifest(&text, url)
}

/// Resolve a root-catalog row for `selected` (mod display name).
/// 1. `names_equal` on `ModName`; else 2. soft-fetch each non-empty `ModLink` until manifest `Name` matches.
fn resolve_root_mod_with_fetch<'a, F>(
    root: &'a RootCatalog,
    selected: &str,
    mut fetch_manifest_by_url: F,
    errors: &mut Vec<String>,
) -> Result<&'a RootModEntry>
where
    F: FnMut(&str, &mut Vec<String>) -> Option<ModificationManifest>,
{
    if let Some(entry) = root
        .mod_datas
        .iter()
        .find(|m| names_equal(&m.mod_name, selected))
    {
        return Ok(entry);
    }

    for root_mod in &root.mod_datas {
        let link = root_mod.mod_link.trim();
        if link.is_empty() {
            continue;
        }
        if let Some(manifest) = fetch_manifest_by_url(link, errors) {
            if names_equal(&manifest.name, selected) {
                return Ok(root_mod);
            }
        }
    }

    Err(anyhow!(
        "no catalog entry matches selected mod \"{selected}\""
    ))
}

fn resolve_root_mod<'a>(
    client: &reqwest::blocking::Client,
    root: &'a RootCatalog,
    selected: &str,
    errors: &mut Vec<String>,
) -> Result<&'a RootModEntry> {
    resolve_root_mod_with_fetch(root, selected, |url, errors| {
        match fetch_manifest(client, url) {
            Ok(manifest) => Some(manifest),
            Err(err) => {
                errors.push(format!("{url}: {err:#}"));
                None
            }
        }
    }, errors)
}

fn soft_fetch_manifest(
    client: &reqwest::blocking::Client,
    url: &str,
    errors: &mut Vec<String>,
) -> Option<CatalogEntry> {
    match fetch_manifest(client, url) {
        Ok(manifest) => {
            if manifest.deprecated || manifest.name.trim().is_empty() {
                None
            } else {
                Some(CatalogEntry {
                    manifest,
                    source_url: url.to_string(),
                })
            }
        }
        Err(err) => {
            errors.push(format!("{url}: {err:#}"));
            None
        }
    }
}

/// Load catalog rows for the given kind. `selected_mod` required for Patches/Addons.
pub fn load_catalog_entries(
    kind: CatalogKind,
    selected_mod: Option<&str>,
) -> Result<(Vec<CatalogEntry>, Vec<String>)> {
    let client = http_client()?;
    let root_text = fetch_text(&client, ZH_CATALOG_URL)?;
    let root: RootCatalog =
        serde_yaml::from_str(&root_text).context("parse GenLauncher root catalog")?;

    let mut errors = Vec::new();
    let mut entries = Vec::new();

    match kind {
        CatalogKind::Mods => {
            for root_mod in &root.mod_datas {
                let link = root_mod.mod_link.trim();
                if link.is_empty() {
                    continue;
                }
                if let Some(entry) = soft_fetch_manifest(&client, link, &mut errors) {
                    entries.push(entry);
                }
            }
        }
        CatalogKind::Patches | CatalogKind::Addons => {
            let selected = selected_mod
                .map(str::trim)
                .filter(|s| !s.is_empty())
                .ok_or_else(|| anyhow!("select a mod before browsing patches/addons"))?;
            let root_mod = resolve_root_mod(&client, &root, selected, &mut errors)?;
            let urls = match kind {
                CatalogKind::Patches => &root_mod.mod_patches,
                CatalogKind::Addons => &root_mod.mod_addons,
                CatalogKind::Mods => unreachable!(),
            };
            for url in urls {
                let link = url.trim();
                if link.is_empty() {
                    continue;
                }
                if let Some(entry) = soft_fetch_manifest(&client, link, &mut errors) {
                    entries.push(entry);
                }
            }
        }
    }

    entries.sort_by(|a, b| {
        a.manifest
            .name
            .to_ascii_lowercase()
            .cmp(&b.manifest.name.to_ascii_lowercase())
            .then_with(|| {
                a.manifest
                    .version
                    .to_ascii_lowercase()
                    .cmp(&b.manifest.version.to_ascii_lowercase())
            })
    });

    Ok((entries, errors))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn names_equal_ignores_case_and_space() {
        assert!(names_equal("Rise of the Reds", "Rise Of The Reds"));
        assert!(names_equal("  Contra ", "contra"));
        assert!(!names_equal("Contra", "RoTR"));
    }

    #[test]
    fn parses_root_catalog_fixture() {
        let yaml = r#"
modDatas:
- ModName: Rise Of The Reds
  ModLink: https://example.com/rotr.yaml
  ModPatches:
  - https://example.com/han.yaml
  ModAddons: []
- ModName: Contra
  ModLink: https://example.com/contra.yaml
  ModPatches: []
  ModAddons:
  - https://example.com/cameos.yaml
AdvData: []
"#;
        let root: RootCatalog = serde_yaml::from_str(yaml).unwrap();
        assert_eq!(root.mod_datas.len(), 2);
        assert_eq!(root.mod_datas[0].mod_name, "Rise Of The Reds");
        assert_eq!(root.mod_datas[0].mod_patches.len(), 1);
        assert_eq!(root.mod_datas[1].mod_addons.len(), 1);
    }

    #[test]
    fn parses_child_manifest_fixture() {
        let yaml = r#"
ModificationType: Mod
Name: Rise of the Reds
Version: 1.87 Public Build 2.0
SimpleDownloadLink: https://example.com/rotr.zip
UIImageSourceLink: https://i.imgur.com/FNgEp6t.png
DiscordLink: https://discord.gg/REcbv37
ModDBLink: https://www.moddb.com/mods/rise-of-the-reds
NewsLink: https://www.moddb.com/mods/rise-of-the-reds/articles
S3HostLink: gen.insave.ovh:9000
S3BucketName: rotr
S3FolderName: rotr-individual-files
S3HostPublicKey: ''
S3HostSecretKey: ''
DependenceName: ''
Deprecated: false
"#;
        let m = parse_manifest(yaml, "fixture").unwrap();
        assert_eq!(m.name, "Rise of the Reds");
        assert_eq!(m.version, "1.87 Public Build 2.0");
        assert_eq!(m.s3_bucket_name, "rotr");
        assert_eq!(m.ui_image_source_link, "https://i.imgur.com/FNgEp6t.png");
        assert!(m.colors_information.is_none());
        assert!(!m.deprecated);
    }

    #[test]
    fn resolve_root_mod_modname_case_insensitive() {
        let yaml = r#"
modDatas:
- ModName: Rise Of The Reds
  ModLink: https://example.com/rotr.yaml
  ModPatches:
  - https://example.com/han.yaml
  ModAddons: []
"#;
        let root: RootCatalog = serde_yaml::from_str(yaml).unwrap();
        let mut errors = Vec::new();
        let entry = resolve_root_mod_with_fetch(
            &root,
            "Rise of the Reds",
            |_url, _errors| None,
            &mut errors,
        )
        .unwrap();
        assert_eq!(entry.mod_name, "Rise Of The Reds");
        assert_eq!(entry.mod_patches.len(), 1);
        assert!(errors.is_empty());
    }

    #[test]
    fn resolve_root_mod_matches_modlink_manifest_name_not_modname() {
        let yaml = r#"
modDatas:
- ModName: Wrong Root Label
  ModLink: https://example.com/rotr.yaml
  ModPatches:
  - https://example.com/han.yaml
  - https://example.com/chi.yaml
  ModAddons: []
"#;
        let root: RootCatalog = serde_yaml::from_str(yaml).unwrap();
        let manifest_yaml = r#"
Name: Rise of the Reds
Version: 1.0
Deprecated: false
"#;
        let manifest = parse_manifest(manifest_yaml, "fixture").unwrap();
        let mut errors = Vec::new();
        let entry = resolve_root_mod_with_fetch(
            &root,
            "Rise of the Reds",
            |url, _errors| {
                if url == "https://example.com/rotr.yaml" {
                    Some(manifest.clone())
                } else {
                    None
                }
            },
            &mut errors,
        )
        .unwrap();
        assert_eq!(entry.mod_name, "Wrong Root Label");
        assert_eq!(entry.mod_patches.len(), 2);
        assert!(errors.is_empty());
    }

    #[test]
    fn resolve_root_mod_none_match_returns_err() {
        let yaml = r#"
modDatas:
- ModName: Other Mod
  ModLink: https://example.com/other.yaml
  ModPatches: []
  ModAddons: []
"#;
        let root: RootCatalog = serde_yaml::from_str(yaml).unwrap();
        let mut errors = Vec::new();
        let err = resolve_root_mod_with_fetch(
            &root,
            "Rise of the Reds",
            |_url, _errors| None,
            &mut errors,
        )
        .unwrap_err();
        assert!(
            err.to_string()
                .contains("no catalog entry matches selected mod"),
            "{err}"
        );
    }

    #[test]
    fn parses_colors_information_fixture() {
        let yaml = r#"
ModificationType: Mod
Name: Contra
Version: 10.0.2
UIImageSourceLink: https://i.imgur.com/BpDlJUt.png
ColorsInformation:
  GenLauncherBorderColor: '#f7e75a'
  GenLauncherActiveColor: '#ffd700'
  GenLauncherDarkFillColor: '#633000'
  GenLauncherDarkBackGround: '#000000'
  GenLauncherListBoxSelectionColor1: '#b36c3b0b'
  GenLauncherButtonSelectionColor: '#cc7b4b00'
  GenLauncherBackgroundImageLink: https://i.imgur.com/IAPoiOt.png
"#;
        let m = parse_manifest(yaml, "fixture").unwrap();
        let colors = m.colors_information.as_ref().expect("colors");
        assert_eq!(colors.border_color, "#f7e75a");
        assert_eq!(colors.active_color, "#ffd700");
        assert_eq!(
            colors.background_image_link,
            "https://i.imgur.com/IAPoiOt.png"
        );
        assert_eq!(m.ui_image_url(), Some("https://i.imgur.com/BpDlJUt.png"));
    }
}
