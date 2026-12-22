//! Read-only release verification. Never extract archive members.
use anyhow::{bail, ensure, Context, Result};
use serde::de::{Deserialize, Deserializer, Error, MapAccess, SeqAccess, Visitor};
use serde_json::{json, Value};
use sha2::{Digest, Sha256};
use std::{
    collections::{BTreeMap, HashSet},
    fmt,
    fs::{self, File},
    io::{Read, Seek, SeekFrom},
    path::{Path, PathBuf},
};
use unicode_casefold::UnicodeCaseFold;
use zip::ZipArchive;
const LIMIT: u64 = 16 << 30;
const FILES: usize = 16384;
const MANIFEST: u64 = 4 << 20;
pub(crate) struct Unique(pub(crate) Value);
struct Json;
impl<'de> Deserialize<'de> for Unique {
    fn deserialize<D: Deserializer<'de>>(d: D) -> Result<Self, D::Error> {
        d.deserialize_any(Json)
    }
}
impl<'de> Visitor<'de> for Json {
    type Value = Unique;
    fn expecting(&self, f: &mut fmt::Formatter) -> fmt::Result {
        f.write_str("JSON without duplicate keys")
    }
    fn visit_map<M: MapAccess<'de>>(self, mut map: M) -> Result<Unique, M::Error> {
        let mut v = json!({});
        while let Some((key, child)) = map.next_entry::<String, Unique>()? {
            if v.get(&key).is_some() {
                return Err(M::Error::custom("Duplicate manifest field"));
            }
            v[key] = child.0;
        }
        Ok(Unique(v))
    }
    fn visit_seq<S: SeqAccess<'de>>(self, mut seq: S) -> Result<Unique, S::Error> {
        let mut v = vec![];
        while let Some(child) = seq.next_element::<Unique>()? {
            v.push(child.0);
        }
        Ok(Unique(Value::Array(v)))
    }
    fn visit_str<E: Error>(self, v: &str) -> Result<Unique, E> {
        Ok(Unique(json!(v)))
    }
    fn visit_u64<E: Error>(self, v: u64) -> Result<Unique, E> {
        Ok(Unique(json!(v)))
    }
    fn visit_i64<E: Error>(self, v: i64) -> Result<Unique, E> {
        Ok(Unique(json!(v)))
    }
    fn visit_f64<E: Error>(self, v: f64) -> Result<Unique, E> {
        Ok(Unique(json!(v)))
    }
    fn visit_bool<E: Error>(self, v: bool) -> Result<Unique, E> {
        Ok(Unique(json!(v)))
    }
    fn visit_unit<E: Error>(self) -> Result<Unique, E> {
        Ok(Unique(Value::Null))
    }
}
pub(crate) fn key(name: &str) -> Result<String> {
    ensure!(
        (1..=512).contains(&name.chars().count()),
        "Invalid path length"
    );
    for p in name.split('/') {
        let stem = p.split('.').next().unwrap_or_default().to_uppercase();
        let device = matches!(stem.as_str(), "CON" | "PRN" | "AUX" | "NUL")
            || ["LPT", "COM"].iter().any(|k| {
                stem.strip_prefix(k)
                    .is_some_and(|s| s.chars().count() == 1 && "123456789¹²³".contains(s))
            });
        ensure!(
            !device
                && !p.is_empty()
                && !p.ends_with(['.', ' '])
                && !p.chars().any(|c| c < ' ' || "\\:*?\"<>|".contains(c)),
            "Unsafe package path {name:?}"
        );
    }
    Ok(name.case_fold().collect())
}
struct Entry {
    asset: String,
    hash: String,
    size: Option<u64>,
}
struct Manifest {
    version: String,
    files: BTreeMap<String, Entry>,
    installer: Option<String>,
}
fn hash(v: &Value) -> Result<String> {
    let s = v.as_str().context("Expected digest")?;
    ensure!(
        s.len() == 64 && s.bytes().all(|c| c.is_ascii_hexdigit()),
        "Invalid SHA-256"
    );
    Ok(s.to_ascii_lowercase())
}
fn manifest(reader: impl Read) -> Result<Manifest> {
    let mut raw = vec![];
    reader.take(MANIFEST + 1).read_to_end(&mut raw)?;
    ensure!(raw.len() as u64 <= MANIFEST, "Manifest too large");
    let v = serde_json::from_slice::<Unique>(raw.strip_prefix(b"\xef\xbb\xbf").unwrap_or(&raw))?.0;
    let version = v["version"].as_str().context("Missing version")?;
    ensure!(
        (1..=128).contains(&version.chars().count()),
        "Invalid version"
    );
    let list = v["files"].as_array().context("Missing files")?;
    ensure!((1..=FILES).contains(&list.len()), "Invalid file count");
    let mut files = BTreeMap::new();
    let mut seen = HashSet::new();
    for f in list {
        let path = f["path"].as_str().context("Missing path")?;
        ensure!(seen.insert(key(path)?), "Duplicate manifest path");
        let asset = f
            .get("asset")
            .unwrap_or(&f["path"])
            .as_str()
            .context("Invalid asset")?;
        key(asset)?;
        let size = if f["size"].is_null() {
            None
        } else {
            Some(
                f["size"]
                    .as_u64()
                    .filter(|s| *s <= LIMIT)
                    .context("Invalid size")?,
            )
        };
        files.insert(
            path.into(),
            Entry {
                asset: asset.into(),
                hash: hash(&f["sha256"])?,
                size,
            },
        );
    }
    let installer = v
        .get("installerSha256")
        .filter(|s| !s.is_null())
        .map(hash)
        .transpose()?;
    ensure!(
        installer.is_none() || !seen.contains("install.ps1"),
        "Duplicate installer"
    );
    Ok(Manifest {
        version: version.into(),
        files,
        installer,
    })
}
impl Manifest {
    fn expected(&self) -> impl Iterator<Item = (&str, &str, &str, Option<u64>)> {
        self.files
            .iter()
            .map(|(k, f)| (k.as_str(), f.asset.as_str(), f.hash.as_str(), f.size))
            .chain(
                self.installer
                    .as_deref()
                    .map(|h| ("Install.ps1", "Install.ps1", h, None)),
            )
    }
    fn same(&self, b: &Self) -> bool {
        self.version == b.version
            && self.files.len() == b.files.len()
            && self
                .files
                .iter()
                .all(|(k, f)| b.files.get(k).is_some_and(|v| v.hash == f.hash))
    }
}
fn verify(reader: impl Read, digest: &str, size: Option<u64>, budget: &mut u64) -> Result<()> {
    let mut sha = Sha256::new();
    let mut stream = reader.take(size.unwrap_or(*budget).min(*budget) + 1);
    let n = std::io::copy(&mut stream, &mut sha)?;
    ensure!(
        n <= *budget && size.is_none_or(|s| s == n),
        "File size mismatch"
    );
    ensure!(
        format!("{:x}", sha.finalize()) == digest,
        "SHA-256 mismatch"
    );
    *budget -= n;
    Ok(())
}
fn assets(root: &Path, m: &Manifest) -> Result<()> {
    let root = root.canonicalize()?;
    let mut budget = LIMIT;
    for (_, name, digest, size) in m.expected() {
        let mut p = root.clone();
        for part in name.split('/') {
            p.push(part);
            let meta = fs::symlink_metadata(&p)?;
            ensure!(!meta.is_symlink(), "Asset link");
            #[cfg(windows)]
            {
                use std::os::windows::fs::MetadataExt;
                ensure!(meta.file_attributes() & 0x400 == 0, "Reparse point");
            }
        }
        ensure!(p.is_file(), "Missing asset {name}");
        verify(File::open(p)?, digest, size, &mut budget).with_context(|| name.to_owned())?;
    }
    Ok(())
}
fn archive(
    path: &Path,
    update: &Manifest,
    embedded: Option<&str>,
    mut allow: HashSet<String>,
) -> Result<()> {
    let mut raw = File::open(path)?;
    let mut zip = ZipArchive::new(File::open(path)?)?;
    ensure!(zip.len() <= FILES, "Too many ZIP members");
    let mut next = zip.central_directory_start();
    let mut files = HashSet::new();
    let mut dirs = HashSet::new();
    let mut parents = HashSet::new();
    let mut seen = HashSet::new();
    let mut total = 0u64;
    for i in 0..zip.len() {
        let f = zip.by_index_raw(i)?;
        // A repeated exact name can be collapsed by the ZIP index. Check every central record.
        ensure!(
            f.central_header_start() == next,
            "Duplicate or missing central record"
        );
        raw.seek(SeekFrom::Start(next))?;
        let mut h = [0; 46];
        raw.read_exact(&mut h)?;
        let field = |i: usize| u16::from_le_bytes([h[i], h[i + 1]]) as u64;
        next += 46 + field(28) + field(30) + field(32);
        let attr = u32::from_le_bytes(h[38..42].try_into()?);
        let mode = (attr >> 16) & 0o170000;
        let dir = f.name().ends_with('/');
        ensure!(
            !f.encrypted()
                && attr & 0x400 == 0
                && (mode == 0 || mode == if dir { 0o040000 } else { 0o100000 })
                && if dir { f.size() == 0 } else { attr & 16 == 0 },
            "Invalid ZIP member"
        );
        let k = key(f.name().strip_suffix('/').unwrap_or(f.name()))?;
        ensure!(seen.insert(k.clone()), "Duplicate ZIP path");
        if dir {
            dirs.insert(k);
            continue;
        }
        ensure!(f.size() <= LIMIT - total, "ZIP too large");
        total += f.size();
        for (pos, _) in k.match_indices('/') {
            parents.insert(k[..pos].to_string());
        }
        files.insert(f.name().to_owned());
    }
    raw.seek(SeekFrom::Start(next))?;
    let mut sig = [0; 4];
    raw.read_exact(&mut sig)?;
    ensure!(
        &sig != b"PK\x01\x02"
            && dirs.is_subset(&parents)
            && seen.difference(&dirs).all(|p| !parents.contains(p)),
        "Invalid ZIP hierarchy"
    );
    let install;
    let m = if let Some(name) = embedded {
        key(name)?;
        allow.insert(name.to_owned());
        install = manifest(zip.by_name(name)?)?;
        ensure!(install.same(update), "Packages differ");
        &install
    } else {
        update
    };
    let mut budget = LIMIT;
    for (p, _, digest, size) in m.expected() {
        ensure!(files.remove(p), "Missing {p}");
        verify(zip.by_name(p)?, digest, size, &mut budget).with_context(|| p.to_owned())?;
    }
    ensure!(files.is_subset(&allow), "Unexpected ZIP entries");
    Ok(())
}
pub fn run(args: &[PathBuf]) -> Result<()> {
    let (source, rest) = args.split_first().context("Expected manifest")?;
    let mut dir = None;
    let mut zip = None;
    let mut embedded = None;
    let mut allow = HashSet::new();
    for pair in rest.chunks(2) {
        let value = pair.get(1).context("Missing argument")?;
        match pair[0].to_str() {
            Some("--assets") => dir = Some(value),
            Some("--zip") => zip = Some(value),
            Some("--embedded") => embedded = Some(value.to_str().context("Invalid name")?),
            Some("--allow") => {
                let name = value.to_str().context("Invalid name")?;
                key(name)?;
                allow.insert(name.to_string());
            }
            _ => bail!("Expected --assets, --zip, --embedded or --allow"),
        }
    }
    ensure!(
        zip.is_some() || (dir.is_some() && embedded.is_none()),
        "Select assets or ZIP"
    );
    let m = manifest(File::open(source)?)?;
    if let Some(d) = dir {
        assets(d, &m)?;
    }
    if let Some(z) = zip {
        archive(z, &m, embedded, allow)?;
    }
    println!("Verified {} ({} payload files).", m.version, m.files.len());
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Write;
    use zip::{write::SimpleFileOptions, ZipWriter};
    #[test]
    fn invalid_manifest() {
        for name in [
            "",
            "a//b",
            "../a",
            "a/COM¹.txt",
            "app/NUL/dir",
            "a\\b",
            "a:b",
            "trailing.",
        ] {
            assert!(key(name).is_err());
        }
        assert_eq!(key("Straße").unwrap(), key("STRASSE").unwrap());
        assert!(serde_json::from_str::<Unique>(r#"{"a":[{"b":1,"b":2}]}"#).is_err());
    }
    #[test]
    fn rejects_duplicate_zip_paths_and_mismatched_updates() -> Result<()> {
        let temp = tempfile::tempdir()?;
        let path = temp.path().join("package.zip");
        let make = |bytes: &[u8]| {
            json!({"version":"1","files":[{"path":"app/data.bin","sha256":format!("{:x}",Sha256::digest(bytes))}]}).to_string()
        };
        let package = make(b"valid");
        let expected = manifest(package.as_bytes())?;
        for (secondary, embedded) in [
            (Some("App/DATA.bin"), package.clone()),
            (None, make(b"changed")),
        ] {
            let mut writer = ZipWriter::new(File::create(&path)?);
            let opts = SimpleFileOptions::default();
            writer.start_file("app/data.bin", opts)?;
            writer.write_all(b"valid")?;
            if let Some(name) = secondary {
                writer.start_file(name, opts)?;
                writer.write_all(b"valid")?;
            }
            writer.start_file("package.json", opts)?;
            writer.write_all(embedded.as_bytes())?;
            writer.finish()?;
            assert!(archive(&path, &expected, Some("package.json"), HashSet::new()).is_err());
        }
        Ok(())
    }
    #[test]
    fn payload_and_nested_directories() -> Result<()> {
        let root = tempfile::tempdir()?;
        let data = b"fixture";
        let name = "app/images/icons/data.bin";
        let v=json!({"version":"1","files":[{"path":name,"asset":"download.bin","size":data.len(),"sha256":format!("{:x}",Sha256::digest(data))}]}).to_string();
        let m = manifest(v.as_bytes())?;
        let file = root.path().join("download.bin");
        fs::write(&file, data)?;
        assets(root.path(), &m)?;
        fs::write(file, b"changed")?;
        assert!(assets(root.path(), &m).is_err());
        let path = root.path().join("install.zip");
        for folder in [
            "app/images/",
            "other/",
            "app/NUL/",
            "app//",
            "../",
            "app/images/icons/data.bin/",
        ] {
            let mut z = ZipWriter::new(File::create(&path)?);
            let opts = SimpleFileOptions::default();
            z.add_directory("app/", opts)?;
            z.add_directory(folder, opts)?;
            z.start_file(name, opts)?;
            z.write_all(data)?;
            z.start_file("package.json", opts)?;
            z.write_all(v.as_bytes())?;
            z.finish()?;
            let result = archive(&path, &m, Some("package.json"), HashSet::new());
            assert_eq!(
                result.is_ok(),
                folder == "app/images/",
                "{folder} {result:?}"
            );
        }
        Ok(())
    }
}
