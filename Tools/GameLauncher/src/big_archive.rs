//! Minimal BIGF archive reader (Win32BIGFileSystem layout).

use std::fs::File;
use std::io::{Read, Seek, SeekFrom};
use std::path::Path;

/// Read one member by path (case-insensitive, `/` or `\`). Returns None if missing or not BIGF.
pub fn read_member(archive: &Path, member: &str) -> Option<Vec<u8>> {
    let mut file = File::open(archive).ok()?;
    let want = normalize_path(member);
    for (path, offset, size) in read_index_public(&mut file).ok()? {
        if normalize_path(&path) == want {
            return read_at(archive, offset, size);
        }
    }
    None
}

/// Read bytes at an index entry.
pub fn read_at(archive: &Path, offset: u32, size: u32) -> Option<Vec<u8>> {
    let mut file = File::open(archive).ok()?;
    file.seek(SeekFrom::Start(offset as u64)).ok()?;
    let mut buf = vec![0u8; size as usize];
    file.read_exact(&mut buf).ok()?;
    Some(buf)
}

fn normalize_path(path: &str) -> String {
    path.replace('\\', "/").to_ascii_lowercase()
}

/// Public index reader for [`crate::game_files`].
pub fn read_index_public(file: &mut File) -> Result<Vec<(String, u32, u32)>, ()> {
    read_index(file)
}

fn read_index(file: &mut File) -> Result<Vec<(String, u32, u32)>, ()> {
    let mut magic = [0u8; 4];
    file.read_exact(&mut magic).map_err(|_| ())?;
    if &magic != b"BIGF" {
        return Err(());
    }
    let mut skip = [0u8; 4];
    file.read_exact(&mut skip).map_err(|_| ())?;
    let count = read_be_u32(file)?;
    let _data_start = read_be_u32(file)?;
    let archive_size = file.seek(SeekFrom::End(0)).map_err(|_| ())? as u32;
    file.seek(SeekFrom::Start(16)).map_err(|_| ())?;
    if count > (archive_size.saturating_sub(16)) / 9 {
        return Err(());
    }
    let mut entries = Vec::with_capacity(count as usize);
    for _ in 0..count {
        let offset = read_be_u32(file)?;
        let size = read_be_u32(file)?;
        if offset > archive_size || size > archive_size.saturating_sub(offset) {
            return Err(());
        }
        let mut name = Vec::new();
        loop {
            let mut ch = [0u8; 1];
            file.read_exact(&mut ch).map_err(|_| ())?;
            if ch[0] == 0 {
                break;
            }
            name.push(ch[0]);
        }
        let path = String::from_utf8_lossy(&name).into_owned();
        entries.push((path, offset, size));
    }
    Ok(entries)
}

fn read_be_u32(file: &mut File) -> Result<u32, ()> {
    let mut buf = [0u8; 4];
    file.read_exact(&mut buf).map_err(|_| ())?;
    Ok(u32::from_be_bytes(buf))
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Write;
    use tempfile::NamedTempFile;

    #[test]
    fn reads_single_member() {
        // Build a tiny BIGF: one file "Data/English/CommandMap.ini" with body "hello".
        let path_bytes = b"Data/English/CommandMap.ini\0";
        let data = b"hello";
        let index_len = 8 + path_bytes.len();
        let data_offset = 16 + index_len;
        let mut archive = Vec::new();
        archive.extend_from_slice(b"BIGF");
        archive.extend_from_slice(&(data_offset as u32 + data.len() as u32).to_le_bytes());
        archive.extend_from_slice(&1u32.to_be_bytes());
        archive.extend_from_slice(&(data_offset as u32).to_be_bytes());
        archive.extend_from_slice(&(data_offset as u32).to_be_bytes());
        archive.extend_from_slice(&(data.len() as u32).to_be_bytes());
        archive.extend_from_slice(path_bytes);
        archive.extend_from_slice(data);

        let mut tmp = NamedTempFile::new().unwrap();
        tmp.write_all(&archive).unwrap();
        let got = read_member(tmp.path(), "Data\\English\\CommandMap.ini").unwrap();
        assert_eq!(got, b"hello");
    }
}
