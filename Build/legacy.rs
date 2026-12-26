//! Keep the last standalone release as a pinned, read-only packaging dependency.
use crate::transaction::{digest, parse, path, read, MAX};
use anyhow::{ensure, Context, Result};
use serde_json::Value;
use std::{
    collections::BTreeMap,
    fs,
    io::{Cursor, Read, Write},
    path::Path,
};
use zip::{write::SimpleFileOptions, ZipArchive, ZipWriter};

fn pinned(root: &Path, name: &str) -> Result<Vec<u8>> {
    let pins: BTreeMap<String, String> = serde_json::from_str(include_str!("legacy.json"))?;
    let b = read(&path(root, name)?, MAX)?;
    ensure!(
        pins.get(name) == Some(&digest(&b)),
        "Invalid release dependency {name}"
    );
    Ok(b)
}
fn archive(root: &Path, name: &str) -> Result<ZipArchive<Cursor<Vec<u8>>>> {
    Ok(ZipArchive::new(Cursor::new(pinned(root, name)?))?)
}
pub fn adapter(root: &Path, platform: &str, name: &str) -> Result<Vec<u8>> {
    let mut z = archive(root, &format!("Dungeon-Runners-Addons{platform}.zip"))?;
    let mut data = Vec::new();
    z.by_name(name)?.read_to_end(&mut data)?;
    Ok(data)
}
fn put(root: &Path, name: &str, b: &[u8]) -> Result<()> {
    let dest = path(root, name)?;
    if dest.exists() {
        ensure!(read(&dest, MAX)? == b, "Conflicting asset {name}");
    } else {
        fs::write(dest, b)?;
    }
    Ok(())
}
pub fn release(base: &Path, build: &Path, version: &str, out: &Path) -> Result<()> {
    ensure!(
        regex::Regex::new(r"^[0-9]+[.][0-9]+[.][0-9]+$")?.is_match(version) && !out.try_exists()?,
        "Invalid version or existing output"
    );
    let temp = tempfile::tempdir_in(out.parent().context("Output parent")?)?;
    let root = temp.path();
    let old_ui = pinned(base, "ui-resources-legacy.json")?;
    put(root, "ui-resources-legacy.json", &old_ui)?;
    for (suffix, meta) in [
        ("", "package.json"),
        ("-Linux", "linux-package.json"),
        ("-Mac", "macOS-package.json"),
    ] {
        let full = format!("Dungeon-Runners-Addons{suffix}.zip");
        let mut src = archive(base, &full)?;
        let mut m = parse(&adapter(base, suffix, meta)?)?;
        m["version"] = Value::from(version);
        let mut payload = BTreeMap::new();
        let mut loader = String::new();
        for f in m["files"].as_array_mut().context("Missing files")? {
            let n = f["path"].as_str().context("Missing path")?.to_owned();
            let asset = f["asset"].as_str().context("Missing asset")?;
            let b = match n.as_str() {
                "Addons/Runtime/Addons.dll" | "Addons/Runtime/ui-resources.json" => {
                    read(&path(build, asset)?, MAX)?
                }
                "d3d9.dll" => {
                    let data = read(&path(build, &n)?, MAX)?;
                    loader = digest(&data);
                    data
                }
                _ if n.ends_with("/addon.ini") => {
                    let current = read(&path(build, &n)?, MAX)?;
                    let previous = adapter(base, suffix, &n)?;
                    if std::str::from_utf8(&previous)?.replace("\r\n", "\n")
                        == std::str::from_utf8(&current)?.replace("\r\n", "\n")
                    {
                        previous
                    } else {
                        current
                    }
                }
                _ => adapter(base, suffix, &n)?,
            };
            put(root, asset, &b)?;
            if asset.starts_with("Update-v7.") {
                put(root, &asset.replace("-v7", ""), &b)?;
            }
            f["sha256"] = Value::from(digest(&b));
            payload.insert(n, b);
        }
        let loaders = m["loaders"].as_array_mut().context("Missing loaders")?;
        if !loaders.iter().any(|v| v == &loader) {
            loaders.push(Value::from(loader));
        }
        if suffix.is_empty() {
            let ps = adapter(base, suffix, "Install.ps1")?;
            put(root, "Install.ps1", &ps)?;
            m["installerSha256"] = Value::from(digest(&ps));
        } else {
            let mut old = m.clone();
            let ui = old["files"]
                .as_array_mut()
                .unwrap()
                .iter_mut()
                .find(|f| f["path"] == "Addons/Runtime/ui-resources.json")
                .context("Missing UI")?;
            ui["sha256"] = Value::from(digest(&old_ui));
            ui["asset"] = Value::from("ui-resources-legacy.json");
            put(root, meta, &serde_json::to_vec_pretty(&old)?)?;
        }
        let bytes = serde_json::to_vec_pretty(&m)?;
        let public = if suffix.is_empty() {
            meta.to_owned()
        } else {
            meta.replace(".json", "-v2.json")
        };
        put(root, &public, &bytes)?;
        payload.insert(meta.to_owned(), bytes);
        let mut writer = ZipWriter::new(fs::File::create(root.join(&full))?);
        for i in 0..src.len() {
            let mut entry = src.by_index(i)?;
            let name = entry.name().to_owned();
            let b = if let Some(b) = payload.remove(&name) {
                b
            } else {
                ensure!(
                    name.starts_with("Install.") || name.ends_with(".txt"),
                    "Unexpected template file"
                );
                let mut b = Vec::new();
                entry.read_to_end(&mut b)?;
                b
            };
            let options = SimpleFileOptions::default()
                .compression_method(zip::CompressionMethod::Deflated)
                .unix_permissions(entry.unix_mode().unwrap_or(0o644) & 0o777);
            writer.start_file(name, options)?;
            writer.write_all(&b)?;
        }
        ensure!(payload.is_empty(), "Missing template files");
        drop(writer.finish()?);
        let update = format!("Dungeon-Runners-Addons{suffix}-Update.zip");
        put(root, &update, &pinned(base, &update)?)?;
    }
    fs::rename(root, out)?;
    Ok(())
}
