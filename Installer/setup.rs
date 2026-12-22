use crate::transaction::*;
use anyhow::{ensure, Context, Result};
use serde_json::Value;
use std::{
    collections::{BTreeMap, HashSet},
    fs,
    path::Path,
};
const LOADER: &str = "d3d9.dll";
const UI: &str = "Addons/Runtime/ui-resources.json";
const REQUIRED: [&str; 5] = [
    LOADER,
    UI,
    "Addons/Runtime/Addons.dll",
    "Addons/DamageMeter/addon.ini",
    "Addons/HideGoldLabels/addon.ini",
];
#[cfg(windows)]
const PLATFORM: (&str, &str, &str, &[&str]) = (
    "windows",
    "package.json",
    "package.json",
    &["Addons/Update.cmd", "Addons/Runtime/Update.ps1"],
);
#[cfg(target_os = "macos")]
const PLATFORM: (&str, &str, &str, &[&str]) = (
    "macos",
    "macOS-package.json",
    "macOS-package-v2.json",
    &["Addons/Update.command", "Addons/Runtime/macOS.py"],
);
#[cfg(not(any(windows, target_os = "macos")))]
const PLATFORM: (&str, &str, &str, &[&str]) = (
    "linux",
    "linux-package.json",
    "linux-package-v2.json",
    &["Addons/Update.sh"],
);
const LICENSES: [(&str, &[u8]); 4] = [
    ("LICENSE", include_bytes!("../LICENSE")),
    (
        "AardvarkAudio-LICENSE",
        include_bytes!("../Source/AardvarkAudio/LICENSE"),
    ),
    (
        "AardvarkUI-LICENSE",
        include_bytes!("../Source/AardvarkUI/LICENSE"),
    ),
    (
        "AardvarkHook-LICENSE",
        include_bytes!("../Source/AardvarkHook/LICENSE"),
    ),
];
fn accepted(list: &Value, hash: &str) -> bool {
    list.as_array().is_some_and(|l| {
        l.iter()
            .any(|v| v.as_str().is_some_and(|s| s.eq_ignore_ascii_case(hash)))
    })
}
fn client(game: &Path, m: &Value) -> Result<()> {
    let exe = read(&path(game, "DungeonRunners.exe")?, MAX)?;
    if let Some(p) = m.get("clientCompatibility") {
        crate::profile::generate(&serde_json::to_vec(p)?)?;
        ensure!(
            (p["minimumSize"].as_u64().unwrap()..=p["maximumSize"].as_u64().unwrap())
                .contains(&(exe.len() as u64)),
            "Unsupported client size"
        );
        for r in p["ranges"].as_array().unwrap() {
            let start = r["offset"].as_u64().unwrap() as usize;
            let len = r["length"].as_u64().unwrap() as usize;
            ensure!(
                accepted(&r["sha256"], &digest(&exe[start..start + len])),
                "Client range mismatch"
            );
        }
    } else {
        ensure!(
            accepted(&m["clients"], &digest(&exe)),
            "Unsupported game version"
        );
    }
    Ok(())
}
pub fn files(m: &Value) -> Result<BTreeMap<&str, &str>> {
    package_files(m, PLATFORM.0, PLATFORM.3)
}
fn package_files<'a>(
    m: &'a Value,
    platform: &str,
    scripts: &[&str],
) -> Result<BTreeMap<&'a str, &'a str>> {
    let native = m.get("setup").is_some();
    if native {
        ensure!(m["setup"] == "rust-v1", "Unsupported setup format");
    }
    let scripts = if native { &[][..] } else { scripts };
    let list = m["files"].as_array().context("Missing files")?;
    ensure!(
        m["schema"] == 1
            && (m["platform"] == platform || platform == "windows" && m.get("platform").is_none())
            && (REQUIRED.len() + scripts.len()..=64).contains(&list.len())
            && m["version"].as_str().is_some_and(|v| !v.is_empty()),
        "Invalid package"
    );
    let mut names = HashSet::new();
    let mut out = BTreeMap::new();
    for f in list {
        let p = f["path"].as_str().context("Missing target")?;
        ensure!(
            target(p)
                && (definition(p) || REQUIRED.contains(&p) || scripts.contains(&p))
                && names.insert(crate::verify::key(p)?),
            "Invalid or duplicate target {p}"
        );
        out.insert(
            p,
            f["sha256"]
                .as_str()
                .filter(|h| valid_hash(h))
                .context("Invalid checksum")?,
        );
    }
    ensure!(
        REQUIRED.iter().chain(scripts).all(|p| out.contains_key(p)),
        "Incomplete package"
    );
    Ok(out)
}
fn selection(game: &Path) -> Result<Option<HashSet<String>>> {
    let p = path(game, "Addons/Runtime/selection.json")?;
    if !p.try_exists()? {
        return Ok(None);
    }
    let m = parse(&read(&p, 8192)?)?;
    let list = m["definitions"].as_array().context("Invalid selection")?;
    ensure!(m["schema"] == 1 && list.len() <= 64, "Invalid selection");
    let mut set = HashSet::new();
    for entry in list {
        let s = entry.as_str().context("Invalid selection")?;
        ensure!(
            definition(s) && set.insert(s.to_owned()),
            "Duplicate or invalid definition"
        );
    }
    Ok(Some(set))
}
fn cache(game: &Path, meta: &Value) -> Result<Vec<u8>> {
    path(game, "game.pki")?;
    path(game, "game.pkg")?;
    let dir = tempfile::tempdir()?;
    let (current, legacy) = crate::skin::resources(game, dir.path())?;
    let actual = parse(&read(&dir.path().join("ui-resources.json"), MAX)?)?;
    let entries = meta["entries"].as_array().context("Missing resources")?;
    ensure!(
        meta["pkiSha1"] == actual["pkiSha1"] && matches!(entries.len(), 7 | 9),
        "Unsupported resources"
    );
    let mut names = HashSet::new();
    for e in entries {
        let name = e["name"].as_str().context("Invalid resource")?;
        ensure!(
            names.insert(name)
                && actual["entries"].as_array().unwrap().iter().any(|a| [
                    "name",
                    "stored_size",
                    "decoded_size",
                    "package_offset",
                    "flags",
                    "storedSha256",
                    "decodedSha256"
                ]
                .iter()
                .all(|k| a[*k] == e[*k])),
            "Invalid resource {name}"
        );
    }
    let data = if entries.len() == 7 { legacy } else { current };
    ensure!(
        meta["size"] == data.len() && meta["sha256"] == digest(&data),
        "UI cache mismatch"
    );
    Ok(data)
}
pub fn install(game: &Path, source: &Path) -> Result<()> {
    let game = &game.canonicalize()?;
    let source = &source.canonicalize()?;
    let m = parse(&read(&path(source, PLATFORM.1)?, 65536)?)?;
    let files = files(&m)?;
    client(game, &m)?;
    let mut payload = BTreeMap::new();
    for (name, h) in files {
        let bytes = read(&path(source, name)?, MAX)?;
        ensure!(digest(&bytes) == h, "Damaged file {name}");
        payload.insert(name, bytes);
    }
    let ui = cache(game, &parse(&payload[UI])?)?;
    let _locks = acquire(game)?;
    client(game, &m)?;
    let selected = selection(game)?;
    let mut updates = vec![];
    let loader = current(&path(game, LOADER)?)?;
    let prev = current(&path(game, "d3d9.previous.dll")?)?;
    let chain = &m["chainLoaders"];
    ensure!(
        chain.is_null()
            || chain.as_array().is_some_and(
                |v| v.len() <= 64 && v.iter().all(|s| s.as_str().is_some_and(valid_hash))
            ),
        "Invalid chain loaders"
    );
    if let Some(ref h) = prev {
        ensure!(accepted(chain, h), "Unknown preserved loader");
    }
    if let Some(ref h) = loader {
        if accepted(chain, h) {
            ensure!(
                prev.as_ref().is_none_or(|old| old == h),
                "Different graphics loader"
            );
            let bytes = read(&path(game, LOADER)?, 16 << 20)?;
            ensure!(digest(&bytes) == *h, "Loader changed");
            updates.push(("d3d9.previous.dll".into(), bytes));
        } else {
            ensure!(
                accepted(&m["loaders"], h) || h == &digest(&payload[LOADER]),
                "Unsupported graphics loader"
            );
        }
    }
    let last = payload.remove(LOADER).unwrap();
    for (name, bytes) in payload {
        if definition(name) && selected.as_ref().is_some_and(|set| !set.contains(name)) {
            continue;
        }
        updates.push((name.to_owned(), bytes));
    }
    updates.push(("Addons/Runtime/ui.bin".into(), ui));
    for (n, b) in LICENSES {
        updates.push((format!("Addons/Licenses/{n}.txt"), b.to_vec()));
    }
    updates.push((LOADER.into(), last));
    let n = apply(game, updates, loader)?;
    println!(
        "Version {} verified, {n} files changed",
        m["version"].as_str().unwrap()
    );
    Ok(())
}
const REPO: &str = "MaxmilianBaron/Dungeon-Runners-Addons";
fn download(url: &str, limit: u64) -> Result<Vec<u8>> {
    let dir = tempfile::tempdir()?;
    let p = dir.path().join("asset");
    #[cfg(windows)]
    let curl =
        std::path::PathBuf::from(std::env::var_os("SystemRoot").context("Missing Windows folder")?)
            .join("System32/curl.exe");
    #[cfg(not(windows))]
    let curl = "curl";
    let status = std::process::Command::new(curl)
        .args([
            "-q",
            "--fail",
            "--silent",
            "--show-error",
            "--location",
            "--max-redirs",
            "5",
            "--max-time",
            "120",
            "--proto",
            "=https",
            "--proto-redir",
            "=https",
            "--user-agent",
            "Dungeon-Runners-Addons",
            "--max-filesize",
            &limit.to_string(),
            "--output",
        ])
        .arg(&p)
        .arg(url)
        .status()?;
    ensure!(status.success(), "Download failed");
    read(&p, limit)
}
pub fn update(game: &Path) -> Result<()> {
    let game = game.canonicalize()?;
    ensure!(
        path(&game, LOADER)?.is_file() && path(&game, "DungeonRunners.exe")?.is_file(),
        "Select an existing installation"
    );
    ready(&game)?;
    let release = parse(&download(
        &format!("https://api.github.com/repos/{REPO}/releases/latest"),
        1 << 20,
    )?)?;
    stage(&game, &release, download)
}
fn stage(
    game: &Path,
    r: &Value,
    mut fetch: impl FnMut(&str, u64) -> Result<Vec<u8>>,
) -> Result<()> {
    let tag = r["tag_name"].as_str().context("Missing tag")?;
    let assets = r["assets"].as_array().context("Missing assets")?;
    ensure!(
        r["draft"] == false
            && r["prerelease"] == false
            && assets.len() <= 80
            && regex::Regex::new(r"^[vV][0-9][A-Za-z0-9._-]{0,63}$")?.is_match(tag),
        "Invalid release"
    );
    let allowed = regex::Regex::new(r"^[a-zA-Z0-9_.-]{1,96}$")?;
    let mut used = HashSet::new();
    let mut asset = |name: &str, expected: Option<&str>, local: Option<&Path>| -> Result<Vec<u8>> {
        ensure!(
            allowed.is_match(name) && used.insert(crate::verify::key(name)?),
            "Invalid asset name"
        );
        let mut matches = assets.iter().filter(|a| a["name"] == name);
        let a = matches.next().context("Missing release asset")?;
        let url = format!("https://github.com/{REPO}/releases/download/{tag}/{name}");
        let limit = if name == PLATFORM.2 { 65536 } else { 16 << 20 };
        let size = a["size"]
            .as_u64()
            .filter(|v| (1..=limit).contains(v))
            .context("Invalid asset size")?;
        let hash = a["digest"]
            .as_str()
            .and_then(|v| v.strip_prefix("sha256:"))
            .filter(|v| valid_hash(v))
            .context("Missing release digest")?;
        ensure!(
            matches.next().is_none()
                && a["browser_download_url"] == url
                && expected.is_none_or(|v| v == hash),
            "Asset mismatch"
        );
        if let Some(p) = local {
            if p.try_exists()? && p.metadata()?.len() == size {
                let b = read(p, size)?;
                if digest(&b) == hash {
                    return Ok(b);
                }
            }
        }
        let b = fetch(&url, size)?;
        ensure!(
            b.len() as u64 == size && digest(&b) == hash,
            "Invalid downloaded asset {name}"
        );
        Ok(b)
    };
    let raw = asset(PLATFORM.2, None, None)?;
    let m = parse(&raw)?;
    files(&m)?;
    client(game, &m)?;
    ensure!(m["version"] == tag[1..], "Version mismatch");
    #[cfg(windows)]
    if m.get("setup").is_none() {
        asset(
            "Install.ps1",
            Some(
                m["installerSha256"]
                    .as_str()
                    .context("Installer checksum")?,
            ),
            None,
        )?;
    }
    let dir = tempfile::tempdir()?;
    fs::write(dir.path().join(PLATFORM.1), raw)?;
    for f in m["files"].as_array().unwrap() {
        let name = f["path"].as_str().unwrap();
        let b = asset(
            f["asset"].as_str().context("Missing asset name")?,
            f["sha256"].as_str(),
            Some(&path(game, name)?),
        )?;
        let dest = path(dir.path(), name)?;
        fs::create_dir_all(dest.parent().unwrap())?;
        fs::write(dest, b)?;
    }
    install(game, dir.path())
}
#[cfg(test)]
#[path = "setup_tests.rs"]
mod tests;

// The launcher owns the transaction lock and selection. Never write into the game here.
pub fn prepare(game: &Path, manifest: &Path, archive: &Path, output: &Path) -> Result<()> {
    use std::io::{Read, Write};
    let m = parse(&read(manifest, 128 * 1024)?)?;
    let expected = package_files(
        &m,
        "windows",
        &["Addons/Update.cmd", "Addons/Runtime/Update.ps1"],
    )?;
    client(game, &m)?;
    let mut zip = zip::ZipArchive::new(std::io::Cursor::new(read(archive, 32 << 20)?))?;
    ensure!(zip.len() <= 512, "Too many entries");
    let mut names = HashSet::new();
    let mut total = 0;
    let mut metadata = None;
    for i in 0..zip.len() {
        let entry = zip.by_index(i)?;
        let name = entry.name().to_owned();
        ensure!(
            entry.is_file() && !entry.is_symlink() && names.insert(crate::verify::key(&name)?),
            "Invalid ZIP entry"
        );
        ensure!(entry.size() <= MAX, "Oversized entry");
        total += entry.size();
        ensure!(total <= 64 << 20, "Oversized package");
        if !expected.contains_key(name.as_str()) && name != "package.json" {
            continue;
        }
        let mut bytes = Vec::new();
        let size = entry.size();
        entry.take(size + 1).read_to_end(&mut bytes)?;
        ensure!(bytes.len() as u64 == size, "Invalid payload size");
        if name == "package.json" {
            ensure!(parse(&bytes)? == m, "Manifest mismatch");
        } else {
            ensure!(digest(&bytes) == expected[name.as_str()], "Damaged payload");
        }
        if name == UI {
            metadata = Some(parse(&bytes)?);
        }
    }
    ensure!(
        names.contains(&crate::verify::key("package.json")?)
            && expected.keys().all(|n| zip.index_for_name(n).is_some())
            && zip.index_for_name("package.json").is_some(),
        "Incomplete archive"
    );
    let bytes = cache(game, &metadata.context("Missing resources")?)?;
    fs::File::create_new(output)?.write_all(&bytes)?;
    Ok(())
}

/// Export a launcher package from a verified Windows distribution without copying scripts.
pub fn package(manifest: &Path, archive: &Path, destination: &Path) -> Result<()> {
    use std::io::{Read, Write};
    use zip::write::SimpleFileOptions;
    let licenses = [
        "LICENSE.txt",
        "Addons/Licenses/LICENSE.txt",
        "Addons/Licenses/AardvarkAudio-LICENSE.txt",
        "Addons/Licenses/AardvarkUI-LICENSE.txt",
        "Addons/Licenses/AardvarkHook-LICENSE.txt",
        "Addons/Licenses/MbedTLS-LICENSE.txt",
        "Addons/Licenses/MozillaCA-LICENSE.txt",
    ];
    let check = |m: &Path, z: &Path, legacy: bool| -> Result<()> {
        let mut args = vec![
            m.to_owned(),
            "--zip".into(),
            z.to_owned(),
            "--embedded".into(),
            "package.json".into(),
        ];
        for item in licenses.into_iter().chain(legacy.then_some("Install.cmd")) {
            args.extend(["--allow".into(), item.into()]);
        }
        crate::verify::run(&args)
    };
    ensure!(!destination.try_exists()?, "Output already exists");
    let mut m = parse(&read(manifest, 128 << 10)?)?;
    let scripts = ["Addons/Update.cmd", "Addons/Runtime/Update.ps1"];
    package_files(&m, "windows", &scripts)?;
    check(manifest, archive, m.get("setup").is_none())?;
    m["files"]
        .as_array_mut()
        .unwrap()
        .retain(|v| !scripts.contains(&v["path"].as_str().unwrap()));
    m.as_object_mut().unwrap().remove("installerSha256");
    m["setup"] = Value::from("rust-v1");
    let expected = package_files(&m, "windows", &scripts)?;
    let parent = destination.parent().context("Missing output parent")?;
    let dir = tempfile::tempdir_in(parent)?;
    let target = dir.path().join("Dungeon-Runners-Addons.zip");
    let meta = dir.path().join("package.json");
    let raw = serde_json::to_vec_pretty(&m)?;
    fs::write(&meta, &raw)?;
    let mut src = zip::ZipArchive::new(fs::File::open(archive)?)?;
    let mut out = zip::ZipWriter::new(fs::File::create(&target)?);
    let options = SimpleFileOptions::default().compression_method(zip::CompressionMethod::Deflated);
    out.start_file("package.json", options)?;
    out.write_all(&raw)?;
    for name in expected.keys().copied().chain(licenses) {
        let mut bytes = Vec::new();
        src.by_name(name)?.take(MAX + 1).read_to_end(&mut bytes)?;
        ensure!(bytes.len() as u64 <= MAX, "Oversized member");
        out.start_file(name, options)?;
        out.write_all(&bytes)?;
    }
    drop(out.finish()?);
    check(&meta, &target, false)?;
    fs::rename(dir.path(), destination)?;
    Ok(())
}
