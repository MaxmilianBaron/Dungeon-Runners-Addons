use crate::package::*;
use anyhow::{ensure, Context, Result};
use serde_json::{json, Value};
use sha2::{Digest, Sha256};
use std::{
    collections::HashMap,
    fs,
    io::{Read, Seek, SeekFrom},
    path::Path,
};
fn hash(data: &[u8]) -> String {
    format!("{:x}", Sha256::digest(data))
}
pub(crate) fn pack(version: &[u8], parts: &[&[u8]]) -> Vec<u8> {
    let mut out = version.to_vec();
    for part in parts {
        out.extend((part.len() as u32).to_le_bytes());
    }
    for part in parts {
        out.extend_from_slice(part);
    }
    out
}
pub fn build(root: &Path, out: &Path) -> Result<()> {
    resources(root, out).map(|_| ())
}
pub fn resources(root: &Path, out: &Path) -> Result<(Vec<u8>, Vec<u8>)> {
    let wanted: Vec<Value> = serde_json::from_str(include_str!("resources.json"))?;
    let mut file = fs::File::open(root.join("game.pkg"))?;
    let mut data = HashMap::new();
    let mut entries = Vec::new();
    for e in index(root)? {
        let Some(spec) = wanted
            .iter()
            .find(|v| v["kind"] == e.kind && v["name"] == e.name)
        else {
            continue;
        };
        let label = spec["label"].as_str().context("Missing resource label")?;
        file.seek(SeekFrom::Start(e.offset as u64))?;
        let mut stored = vec![0; e.stored];
        file.read_exact(&mut stored)?;
        let decoded = if e.flags & 1 != 0 {
            inflate(&stored, e.size)?
        } else {
            stored.clone()
        };
        let digest = hash(&decoded);
        ensure!(
            decoded.len() == e.size && spec["sha256"] == digest,
            "Invalid {label}"
        );
        ensure!(data.insert(label, decoded).is_none(), "Duplicate resource");
        entries.push(json!({"entry_id":e.id,"type_code":e.kind,"name":e.name,"package_offset":e.offset,"stored_size":e.stored,"decoded_size":e.size,"flags":e.flags,"storedSha256":hash(&stored),"decodedSha256":digest}));
    }
    ensure!(
        data.len() == 9 && data["Metrics"].len() == 512,
        "Incomplete UI"
    );
    let mut parts = Vec::new();
    let mut header = String::from("#pragma once\n#include <cstdint>\n");
    for label in ["Button", "Frame", "Font"] {
        let raw = &data[label];
        let w = word(raw, 16)?;
        ensure!(
            raw.starts_with(b"DDS ")
                && raw.get(84..88) == Some(b"DXT3")
                && w == word(raw, 12)?
                && matches!(w, 512 | 1024),
            "Unsupported texture"
        );
        parts.push(raw.get(128..128 + w * w).context("Missing pixels")?);
        header.push_str(&format!("constexpr unsigned Skin{label}Size = {w};\n"));
    }
    let mut metrics = Vec::new();
    for (i, pair) in data["Metrics"].as_chunks::<2>().0.iter().enumerate() {
        let width = u16::from_le_bytes(*pair);
        ensure!(
            !(32..127).contains(&i) || width <= 30,
            "Invalid font metrics"
        );
        metrics.push((width as u8).wrapping_add(2));
    }
    ensure!(data["Sylfaen"].starts_with(&[0, 1, 0, 0]), "Invalid font");
    parts.push(&metrics);
    parts.push(&data["Sylfaen"]);
    let legacy = pack(b"DRUI0001", &parts);
    parts.push(&data["Well"]);
    parts.push(&data["WellReady"]);
    let blob = pack(b"DRUI0002", &parts);
    for (suffix, bytes) in [("", &blob), ("Legacy", &legacy)] {
        header.push_str(&format!("constexpr unsigned Skin{suffix}FileSize = {};\nstatic const char* Skin{suffix}FileSha256 = \"{}\";\n",bytes.len(),hash(bytes)));
    }
    fs::create_dir_all(out)?;
    fs::write(out.join("ui.bin"), &blob)?;
    let resources =
        json!({"pkiSha1":INDEX_HASH,"sha256":hash(&blob),"size":blob.len(),"entries":entries});
    let provenance = json!({"pkiSha1":INDEX_HASH,"entries":entries});
    for (file, body) in [
        ("native_skin.generated.h", header),
        (
            "ui-resources.json",
            serde_json::to_string_pretty(&resources)? + "\n",
        ),
        (
            "native-skin-provenance.json",
            serde_json::to_string_pretty(&provenance)? + "\n",
        ),
    ] {
        fs::write(
            out.join(file),
            if cfg!(windows) {
                body.replace("\n", "\r\n")
            } else {
                body
            },
        )?;
    }
    Ok((blob, legacy))
}

#[test]
fn legacy_and_current_layout() {
    let parts: [&[u8]; 2] = [b"abc", b"x"];
    assert_eq!(
        pack(b"DRUI0002", &parts),
        b"DRUI0002\x03\0\0\0\x01\0\0\0abcx"
    );
}
