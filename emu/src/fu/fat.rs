// SPDX-License-Identifier: BSD-2-Clause-Patent
//! A FAT16 disk for the UEFI shell under QEMU: files in the root directory,
//! long names both ways.  (QEMU's own directory-backed FAT, `fat:rw:`, loses
//! the tail of large files the guest writes.)

use crate::util::{put32, u32le};

const SECTOR: usize = 512;
const SPC: usize = 8; // 4 KiB clusters
const TOTAL: usize = 128 << 20;
const RESERVED: usize = 4;
const ROOT_ENTRIES: usize = 512;
const CLUSTER: usize = SPC * SECTOR;

struct Geometry {
    total: usize,
    fat_sectors: usize,
    clusters: usize,
    root_off: usize,
    data_off: usize,
}

fn geometry() -> Geometry {
    let total = TOTAL / SECTOR;
    let root = ROOT_ENTRIES * 32 / SECTOR;
    let mut fat_sectors = 1;
    loop {
        let clusters = (total - RESERVED - 2 * fat_sectors - root) / SPC;
        let need = ((clusters + 2) * 2).div_ceil(SECTOR);
        if need <= fat_sectors {
            let root_off = (RESERVED + 2 * fat_sectors) * SECTOR;
            return Geometry { total, fat_sectors, clusters, root_off, data_off: root_off + root * SECTOR };
        }
        fat_sectors = need;
    }
}

fn put16(b: &mut [u8], o: usize, v: u16) {
    b[o..o + 2].copy_from_slice(&v.to_le_bytes());
}

fn u16le(b: &[u8], o: usize) -> u16 {
    u16::from_le_bytes([b[o], b[o + 1]])
}

/// A name that fits 8.3 as it is (upper case): no long name entries.
fn is_83(name: &str) -> bool {
    let (base, ext) = name.split_once('.').unwrap_or((name, ""));
    name == name.to_uppercase()
        && (1..=8).contains(&base.len())
        && ext.len() <= 3
        && !ext.contains('.')
        && base.chars().chain(ext.chars()).all(|c| c.is_ascii_alphanumeric() || c == '_' || c == '-')
}

fn short_name(name: &str, n: usize) -> [u8; 11] {
    let mut out = [b' '; 11];
    if is_83(name) {
        let (base, ext) = name.split_once('.').unwrap_or((name, ""));
        out[..base.len()].copy_from_slice(base.as_bytes());
        out[8..8 + ext.len()].copy_from_slice(ext.as_bytes());
        return out;
    }
    let up = name.to_uppercase();
    let (base, ext) = up.rsplit_once('.').unwrap_or((&up, ""));
    let keep: String = base.chars().filter(|c| c.is_ascii_alphanumeric()).take(6).collect();
    let b = format!("{keep}~{n}");
    out[..b.len().min(8)].copy_from_slice(&b.as_bytes()[..b.len().min(8)]);
    let e: String = ext.chars().filter(|c| c.is_ascii_alphanumeric()).take(3).collect();
    out[8..8 + e.len()].copy_from_slice(e.as_bytes());
    out
}

/// A FAT16 volume (no partition table) holding `files` in its root directory.
pub fn image(files: &[(String, Vec<u8>)]) -> Vec<u8> {
    let g = geometry();
    let mut img = vec![0u8; TOTAL];
    let bs = &mut img[..SECTOR];
    bs[0..3].copy_from_slice(&[0xEB, 0x3C, 0x90]);
    bs[3..11].copy_from_slice(b"MSWIN4.1");
    put16(bs, 11, SECTOR as u16);
    bs[13] = SPC as u8;
    put16(bs, 14, RESERVED as u16);
    bs[16] = 2;
    put16(bs, 17, ROOT_ENTRIES as u16);
    bs[21] = 0xF8;
    put16(bs, 22, g.fat_sectors as u16);
    put16(bs, 24, 63);
    put16(bs, 26, 255);
    put32(bs, 32, g.total as u32);
    bs[36] = 0x80;
    bs[38] = 0x29;
    put32(bs, 39, 0x4650_4455);
    bs[43..54].copy_from_slice(b"FLASHUPDATE");
    bs[54..62].copy_from_slice(b"FAT16   ");
    bs[510] = 0x55;
    bs[511] = 0xAA;

    let mut fat = vec![0u16; g.clusters + 2];
    fat[0] = 0xFFF8;
    fat[1] = 0xFFFF;
    let (mut next, mut slot, mut seq) = (2usize, 0usize, 1usize);
    for (name, data) in files {
        let n = data.len().div_ceil(CLUSTER);
        let first = if n > 0 { next } else { 0 };
        for i in 0..n {
            fat[next + i] = if i + 1 < n { (next + i + 1) as u16 } else { 0xFFFF };
        }
        if n > 0 {
            let o = g.data_off + (first - 2) * CLUSTER;
            img[o..o + data.len()].copy_from_slice(data);
        }
        next += n;
        let short = short_name(name, seq);
        if !is_83(name) {
            seq += 1;
            let mut csum = 0u8;
            for &b in &short {
                csum = (csum >> 1 | csum << 7).wrapping_add(b);
            }
            let mut u: Vec<u8> = name.encode_utf16().chain([0]).flat_map(|c| c.to_le_bytes()).collect();
            while u.len() % 26 != 0 {
                u.push(0xFF);
            }
            let parts: Vec<&[u8]> = u.chunks(26).collect();
            for k in (1..=parts.len()).rev() {
                let c = parts[k - 1];
                let e = &mut img[g.root_off + 32 * slot..g.root_off + 32 * slot + 32];
                e[0] = k as u8 | if k == parts.len() { 0x40 } else { 0 };
                e[1..11].copy_from_slice(&c[0..10]);
                e[11] = 0x0F;
                e[13] = csum;
                e[14..26].copy_from_slice(&c[10..22]);
                e[28..32].copy_from_slice(&c[22..26]);
                slot += 1;
            }
        }
        let e = &mut img[g.root_off + 32 * slot..g.root_off + 32 * slot + 32];
        e[0..11].copy_from_slice(&short);
        e[11] = 0x20;
        put16(e, 26, first as u16);
        put32(e, 28, data.len() as u32);
        slot += 1;
    }
    assert!(slot <= ROOT_ENTRIES && next <= g.clusters + 2, "the FAT disk is too small");
    for k in 0..2 {
        let o = (RESERVED + k * g.fat_sectors) * SECTOR;
        for (i, v) in fat.iter().enumerate() {
            put16(&mut img, o + 2 * i, *v);
        }
    }
    img
}

/// The root directory's files (long names where there are any).
pub fn files(img: &[u8]) -> Vec<(String, Vec<u8>)> {
    let g = geometry();
    let fat_off = RESERVED * SECTOR;
    let mut out = Vec::new();
    let mut lfn: Vec<(u8, Vec<u8>)> = Vec::new();
    for i in 0..ROOT_ENTRIES {
        let e = &img[g.root_off + 32 * i..g.root_off + 32 * i + 32];
        match e[0] {
            0 => break,
            0xE5 => {
                lfn.clear();
                continue;
            }
            _ => {}
        }
        if e[11] == 0x0F {
            let mut part = e[1..11].to_vec();
            part.extend_from_slice(&e[14..26]);
            part.extend_from_slice(&e[28..32]);
            lfn.push((e[0] & 0x1F, part));
            continue;
        }
        if e[11] & 0x18 != 0 {
            lfn.clear();
            continue;
        }
        let name = if !lfn.is_empty() {
            lfn.sort_by_key(|(k, _)| *k);
            let raw: Vec<u16> = lfn.iter().flat_map(|(_, p)| p.chunks(2).map(|c| u16le(c, 0))).collect();
            let end = raw.iter().position(|&c| c == 0 || c == 0xFFFF).unwrap_or(raw.len());
            String::from_utf16_lossy(&raw[..end])
        } else {
            let mut base = String::from_utf8_lossy(&e[0..8]).trim_end().to_string();
            let mut ext = String::from_utf8_lossy(&e[8..11]).trim_end().to_string();
            if e[12] & 0x08 != 0 {
                base = base.to_lowercase();
            }
            if e[12] & 0x10 != 0 {
                ext = ext.to_lowercase();
            }
            if ext.is_empty() { base } else { format!("{base}.{ext}") }
        };
        lfn.clear();
        let size = u32le(e, 28) as usize;
        let mut c = u16le(e, 26) as usize;
        let mut data = Vec::with_capacity(size);
        while (2..0xFFF8).contains(&c) && data.len() < size {
            let o = g.data_off + (c - 2) * CLUSTER;
            data.extend_from_slice(&img[o..o + CLUSTER]);
            c = u16le(img, fat_off + 2 * c) as usize;
        }
        data.truncate(size);
        out.push((name, data));
    }
    out
}

#[cfg(test)]
mod tests {
    #[test]
    fn round_trip() {
        let mut big = vec![0u8; 8 << 20];
        for (i, b) in big.iter_mut().enumerate() {
            *b = (i * 7 + i / 4096) as u8;
        }
        let files = vec![
            ("FlashUpdate.efi".to_string(), vec![1u8; 100_000]),
            ("nor.bin".to_string(), big),
            ("A.TXT".to_string(), b"hello".to_vec()),
            ("BootLoader3.bin".to_string(), vec![9u8; 5000]),
            ("empty.bin".to_string(), vec![]),
        ];
        assert_eq!(super::files(&super::image(&files)), files);
    }
}
