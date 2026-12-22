use anyhow::{ensure, Context, Result};
use flate2::read::ZlibDecoder;
use sha1::{Digest, Sha1};
use std::{fs, io::Read, path::Path};
pub const INDEX_HASH: &str = "09b7cc6479dba96dbc8090f65a0f5720de605329";
pub struct Entry {
    pub id: usize,
    ordinal: usize,
    name_offset: usize,
    crc: usize,
    native: [u8; 20],
    pub kind: usize,
    pub name: String,
    pub stored: usize,
    pub offset: usize,
    pub size: usize,
    pub flags: usize,
}
pub fn inflate(raw: &[u8], limit: usize) -> Result<Vec<u8>> {
    let mut data = Vec::new();
    ZlibDecoder::new(raw)
        .take(limit as u64 + 1)
        .read_to_end(&mut data)?;
    ensure!(data.len() <= limit, "Decompression limit exceeded");
    Ok(data)
}
pub fn word(data: &[u8], pos: usize) -> Result<usize> {
    Ok(u32::from_le_bytes(
        data.get(pos..pos + 4)
            .context("Truncated record")?
            .try_into()?,
    ) as usize)
}
pub fn index(root: &Path) -> Result<Vec<Entry>> {
    let raw = fs::read(root.join("game.pki"))?;
    ensure!(
        format!("{:x}", Sha1::digest(&raw)) == INDEX_HASH,
        "Unsupported game.pki"
    );
    decode(&raw)
}
fn decode(raw: &[u8]) -> Result<Vec<Entry>> {
    ensure!(
        raw.len() > 24 && word(raw, 0)? == 3 && word(raw, 4)? == 1,
        "Invalid PKI header"
    );
    let data = inflate(&raw[24..], 32 << 20)?;
    let mut entries = Vec::new();
    let table = 84 + 30893 * 44;
    ensure!(
        data.len() == table + 4 + word(&data, table)?,
        "Invalid name table"
    );
    for kind in 0..21 {
        for ordinal in 0..word(&data, 4 * kind)? {
            let pos = 84 + entries.len() * 44;
            ensure!(pos < table, "Too many entries");
            let name = data
                .get(table + 4 + word(&data, pos)?..)
                .context("Invalid name offset")?;
            let end = name
                .iter()
                .position(|b| *b == 0)
                .context("Unterminated name")?;
            entries.push(Entry {
                id: entries.len() + 1,
                kind,
                ordinal,
                name_offset: word(&data, pos)?,
                crc: word(&data, pos + 4)?,
                native: data[pos + 24..pos + 44].try_into()?,
                name: std::str::from_utf8(&name[..end])?.into(),
                stored: word(&data, pos + 8)?,
                offset: word(&data, pos + 12)?,
                size: word(&data, pos + 16)?,
                flags: word(&data, pos + 20)?,
            });
        }
    }
    ensure!(entries.len() == 30893, "Incomplete index");
    Ok(entries)
}

pub fn export(path: &Path) -> Result<()> {
    use std::io::{stdout, BufWriter, Write};
    let raw = fs::read(path)?;
    let entries = decode(&raw)?;
    let mut out = BufWriter::new(stdout().lock());
    serde_json::to_writer(&mut out, &raw[8..24])?;
    writeln!(out)?;
    for e in entries {
        serde_json::to_writer(
            &mut out,
            &serde_json::json!([
                e.id,
                e.id - 1,
                e.kind,
                e.ordinal,
                e.name,
                e.name_offset,
                e.crc,
                e.stored,
                e.offset,
                e.size,
                e.flags,
                e.native
            ]),
        )?;
        writeln!(out)?;
    }
    out.flush()?;
    Ok(())
}
#[test]
fn rejects_bad_index() {
    assert!(decode(&[]).is_err());
    assert!(decode(&[0; 32]).is_err());
}
