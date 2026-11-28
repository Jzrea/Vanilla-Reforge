//! Detect 32/64-bit from a Windows PE image (generals.exe).

use std::fs::File;
use std::io::{Read, Seek, SeekFrom};
use std::path::Path;

const IMAGE_FILE_MACHINE_I386: u16 = 0x014c;
const IMAGE_FILE_MACHINE_AMD64: u16 = 0x8664;
const IMAGE_FILE_MACHINE_ARM64: u16 = 0xaa64;

/// `"32bit"` / `"64bit"` from the PE COFF Machine field, or `None` if not a readable PE.
pub fn pe_bit_label(path: impl AsRef<Path>) -> Option<&'static str> {
    pe_bit_label_from_reader(&mut File::open(path.as_ref()).ok()?)
}

fn pe_bit_label_from_reader(r: &mut (impl Read + Seek)) -> Option<&'static str> {
    let mut dos = [0u8; 0x40];
    r.read_exact(&mut dos).ok()?;
    if &dos[0..2] != b"MZ" {
        return None;
    }
    let e_lfanew = u32::from_le_bytes(dos[0x3c..0x40].try_into().ok()?) as u64;
    r.seek(SeekFrom::Start(e_lfanew)).ok()?;
    let mut pe = [0u8; 6];
    r.read_exact(&mut pe).ok()?;
    if &pe[0..4] != b"PE\0\0" {
        return None;
    }
    let machine = u16::from_le_bytes([pe[4], pe[5]]);
    match machine {
        IMAGE_FILE_MACHINE_I386 => Some("32bit"),
        IMAGE_FILE_MACHINE_AMD64 | IMAGE_FILE_MACHINE_ARM64 => Some("64bit"),
        _ => None,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Cursor;

    fn pe_bytes(machine: u16) -> Vec<u8> {
        let mut buf = vec![0u8; 0x80];
        buf[0] = b'M';
        buf[1] = b'Z';
        buf[0x3c] = 0x40; // e_lfanew
        buf[0x40] = b'P';
        buf[0x41] = b'E';
        buf[0x42] = 0;
        buf[0x43] = 0;
        let m = machine.to_le_bytes();
        buf[0x44] = m[0];
        buf[0x45] = m[1];
        buf
    }

    #[test]
    fn detects_i386_as_32bit() {
        let bytes = pe_bytes(IMAGE_FILE_MACHINE_I386);
        assert_eq!(
            pe_bit_label_from_reader(&mut Cursor::new(bytes)),
            Some("32bit")
        );
    }

    #[test]
    fn detects_amd64_as_64bit() {
        let bytes = pe_bytes(IMAGE_FILE_MACHINE_AMD64);
        assert_eq!(
            pe_bit_label_from_reader(&mut Cursor::new(bytes)),
            Some("64bit")
        );
    }

    #[test]
    fn detects_arm64_as_64bit() {
        let bytes = pe_bytes(IMAGE_FILE_MACHINE_ARM64);
        assert_eq!(
            pe_bit_label_from_reader(&mut Cursor::new(bytes)),
            Some("64bit")
        );
    }

    #[test]
    fn rejects_non_pe() {
        assert_eq!(
            pe_bit_label_from_reader(&mut Cursor::new(b"not a pe".to_vec())),
            None
        );
    }
}
