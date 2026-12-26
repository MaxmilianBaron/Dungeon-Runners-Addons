use crate::package;
use anyhow::{ensure, Context, Result};
use sha2::{Digest, Sha256};
use std::{
    collections::HashSet,
    fmt::Write,
    fs,
    io::{Read, Seek, SeekFrom},
    path::Path,
};

pub fn generate(game: &Path, out: &Path) -> Result<()> {
    let catalog: Vec<serde_json::Value> =
        serde_json::from_slice(&fs::read(out.join("bank-catalog.json"))?)?;
    let wanted = catalog
        .iter()
        .map(|r| r["icon"].as_str().context("Missing bank icon"))
        .collect::<Result<HashSet<_>>>()?;
    let mut textures = package::index(game)?
        .into_iter()
        .filter(|e| e.kind == 2)
        .map(|e| (e.name.to_lowercase(), e))
        .filter(|(name, _)| wanted.contains(name.as_str()))
        .collect::<Vec<_>>();
    textures.sort_by(|a, b| a.0.cmp(&b.0));
    let mut pkg = fs::File::open(game.join("game.pkg"))?;
    let mut header=String::from("#pragma once\n#include <cstdint>\nstruct TradeIconAsset { const char* name; uint64_t offset; unsigned stored, decoded; bool compressed; const char* sha256; };\ninline constexpr TradeIconAsset TradeIconAssets[] = {\n");
    let mut seen = HashSet::new();
    for (name, e) in textures {
        ensure!(
            !seen.contains(&name)
                && (1..=524288).contains(&e.stored)
                && (129..=1048576).contains(&e.size),
            "Invalid trade icon {name}"
        );
        pkg.seek(SeekFrom::Start(e.offset as u64))?;
        let mut stored = vec![0; e.stored];
        pkg.read_exact(&mut stored)?;
        let compressed = e.flags & 1 != 0;
        let digest = Sha256::digest(&stored);
        let raw = if compressed {
            package::inflate(&stored, e.size)?
        } else {
            stored
        };
        ensure!(raw.len() == e.size, "Incomplete icon {name}");
        if !raw.starts_with(b"DDS ") {
            continue;
        }
        writeln!(
            header,
            "    {{{},{},{},{},{compressed},\"{digest:x}\"}},",
            serde_json::to_string(&name)?,
            e.offset,
            e.stored,
            e.size
        )?;
        seen.insert(name);
    }
    ensure!(!seen.is_empty(), "No supported trade icons");
    header.push_str("};\n");
    #[cfg(windows)]
    let header = header.replace('\n', "\r\n");
    fs::write(out.join("trade_icons.generated.h"), header)?;
    eprintln!("Indexed {} item icons", seen.len());
    Ok(())
}
