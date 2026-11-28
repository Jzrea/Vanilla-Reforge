//! Install_Final.bmp resolution and vanilla restoration for game launches.

use anyhow::{bail, Context};
use image::DynamicImage;
use std::fs;
use std::path::{Path, PathBuf};

const SPLASH_NAME: &str = "Install_Final.bmp";
const BACKUP_NAME: &str = "Install_Final.bmp.vanilla.bak";

/// Loads a launcher hero image, accepting only image files decoded by `image`.
pub fn load_hero_splash(path: impl AsRef<Path>) -> anyhow::Result<DynamicImage> {
    let path = path.as_ref();
    image::ImageReader::open(path)
        .with_context(|| format!("cannot open splash {}", path.display()))?
        .with_guessed_format()?
        .decode()
        .with_context(|| format!("cannot decode splash {}", path.display()))
}

/// Selects a version splash first, then the game's current splash.
pub fn resolve_splash(game_dir: impl AsRef<Path>, selected_version: Option<&Path>) -> Option<PathBuf> {
    if let Some(version) = selected_version {
        let selected = version.join(SPLASH_NAME);
        if selected.is_file() {
            return Some(selected);
        }
    }
    let game = game_dir.as_ref().join(SPLASH_NAME);
    game.is_file().then_some(game)
}

/// Saves the original game splash once and leaves later launches untouched.
pub fn backup_vanilla(game_dir: impl AsRef<Path>) -> anyhow::Result<PathBuf> {
    let game_dir = game_dir.as_ref();
    let original = game_dir.join(SPLASH_NAME);
    let backup = game_dir.join(BACKUP_NAME);
    if !backup.is_file() {
        if !original.is_file() {
            bail!("game splash does not exist: {}", original.display());
        }
        fs::copy(&original, &backup)?;
    }
    Ok(backup)
}

/// Restores the backed-up vanilla splash, if one exists.
pub fn restore_vanilla(game_dir: impl AsRef<Path>) -> anyhow::Result<bool> {
    let game_dir = game_dir.as_ref();
    let backup = game_dir.join(BACKUP_NAME);
    if !backup.is_file() {
        return Ok(false);
    }
    fs::copy(backup, game_dir.join(SPLASH_NAME))?;
    Ok(true)
}

/// Backs up vanilla once and copies the resolved mod splash into the game dir.
/// Passing `None` restores vanilla instead (the Vanilla/deselected behavior).
pub fn prepare_launch(game_dir: impl AsRef<Path>, selected_version: Option<&Path>) -> anyhow::Result<()> {
    let game_dir = game_dir.as_ref();
    if selected_version.is_none() {
        restore_vanilla(game_dir)?;
        return Ok(());
    }
    backup_vanilla(game_dir)?;
    let source = resolve_splash(game_dir, selected_version).context("no splash available")?;
    let destination = game_dir.join(SPLASH_NAME);
    if source != destination {
        fs::copy(source, destination)?;
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use image::{ImageBuffer, ImageFormat, Rgb};
    use std::fs::File;

    fn write_bmp(path: &Path, color: [u8; 3]) {
        let image = ImageBuffer::<Rgb<u8>, _>::from_pixel(1, 1, Rgb(color));
        image.save_with_format(path, ImageFormat::Bmp).unwrap();
    }

    #[test]
    fn prefers_version_splash_and_loads_bmp() {
        let temp = tempfile::tempdir().unwrap();
        let game = temp.path().join("game");
        let version = temp.path().join("version");
        fs::create_dir_all(&game).unwrap();
        fs::create_dir_all(&version).unwrap();
        write_bmp(&game.join(SPLASH_NAME), [0, 0, 0]);
        write_bmp(&version.join(SPLASH_NAME), [255, 0, 0]);

        assert_eq!(resolve_splash(&game, Some(&version)), Some(version.join(SPLASH_NAME)));
        assert_eq!(load_hero_splash(version.join(SPLASH_NAME)).unwrap().width(), 1);
    }

    #[test]
    fn backs_up_once_and_restores_vanilla() {
        let temp = tempfile::tempdir().unwrap();
        let game = temp.path();
        let version = temp.path().join("version");
        fs::create_dir_all(&version).unwrap();
        write_bmp(&game.join(SPLASH_NAME), [0, 0, 0]);
        write_bmp(&version.join(SPLASH_NAME), [255, 0, 0]);

        prepare_launch(game, Some(&version)).unwrap();
        let backup_bytes = fs::read(game.join(BACKUP_NAME)).unwrap();
        prepare_launch(game, None).unwrap();
        assert_eq!(fs::read(game.join(SPLASH_NAME)).unwrap(), backup_bytes);
        let _ = File::open(game.join(BACKUP_NAME)).unwrap();
    }
}
