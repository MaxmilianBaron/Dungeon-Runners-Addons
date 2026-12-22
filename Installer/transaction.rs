use crate::verify::{key, Unique};
use anyhow::{ensure, Context, Result};
use serde_json::{json, Value};
use sha2::{Digest, Sha256};
use std::{
    collections::HashSet,
    fs::{self, File, OpenOptions},
    io::{Read, Write},
    path::{Path, PathBuf},
};
const JOURNAL: &str = ".dr-client/android-addon-install.json";
const OWNER: &str = "Dungeon-Runners-Launcher:1";
pub const MAX: u64 = 32 << 20;
pub fn digest(b: &[u8]) -> String {
    format!("{:x}", Sha256::digest(b))
}
pub fn parse(b: &[u8]) -> Result<Value> {
    Ok(serde_json::from_slice::<Unique>(b.strip_prefix(b"\xef\xbb\xbf").unwrap_or(b))?.0)
}
pub fn path(root: &Path, rel: &str) -> Result<PathBuf> {
    key(rel)?;
    let mut p = root.to_owned();
    for part in rel.split('/') {
        p.push(part);
        match p.symlink_metadata() {
            Ok(m) => {
                ensure!(!m.is_symlink(), "Linked path {rel}");
                #[cfg(windows)]
                {
                    use std::os::windows::fs::MetadataExt;
                    ensure!(m.file_attributes() & 0x400 == 0, "Reparse point {rel}");
                }
            }
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => (),
            Err(e) => return Err(e.into()),
        }
    }
    Ok(p)
}
pub fn read(p: &Path, max: u64) -> Result<Vec<u8>> {
    let m = p.metadata()?;
    ensure!(
        m.is_file() && m.len() <= max,
        "Invalid file {}",
        p.display()
    );
    let mut b = vec![];
    File::open(p)?.take(max + 1).read_to_end(&mut b)?;
    ensure!(b.len() as u64 == m.len(), "File changed during read");
    Ok(b)
}
pub fn current(p: &Path) -> Result<Option<String>> {
    if p.try_exists()? {
        Ok(Some(digest(&read(p, MAX)?)))
    } else {
        Ok(None)
    }
}
fn write(p: &Path, b: &[u8], replace: bool) -> Result<()> {
    let parent = p.parent().context("No parent")?;
    fs::create_dir_all(parent)?;
    let mut tmp = tempfile::NamedTempFile::new_in(parent)?;
    tmp.write_all(b)?;
    tmp.as_file().sync_all()?;
    #[cfg(unix)]
    if matches!(
        p.extension().and_then(|v| v.to_str()),
        Some("command" | "sh")
    ) {
        use std::os::unix::fs::PermissionsExt;
        tmp.as_file()
            .set_permissions(fs::Permissions::from_mode(0o755))?;
    }
    if replace {
        tmp.persist(p)?;
    } else {
        tmp.persist_noclobber(p)?;
    }
    #[cfg(unix)]
    File::open(parent)?.sync_all()?;
    Ok(())
}
pub fn valid_hash(s: &str) -> bool {
    s.len() == 64
        && s.bytes()
            .all(|c| c.is_ascii_hexdigit() && !c.is_ascii_uppercase())
}
pub fn target(s: &str) -> bool {
    matches!(
        s,
        "d3d9.dll"
            | "Addons/Runtime/Addons.dll"
            | "Addons/Runtime/ui-resources.json"
            | "Addons/Runtime/Update.ps1"
            | "Addons/Update.cmd"
            | "Addons/Update.sh"
            | "Addons/Update.command"
            | "Addons/Runtime/macOS.py"
    ) || definition(s)
}
fn simple(s: &str) -> bool {
    !s.is_empty()
        && s.bytes()
            .all(|b| b.is_ascii_alphanumeric() || b"_-".contains(&b))
}
pub fn definition(s: &str) -> bool {
    s.strip_prefix("Addons/")
        .and_then(|v| v.strip_suffix("/addon.ini"))
        .is_some_and(simple)
}
fn allowed(s: &str) -> bool {
    target(s)
        || matches!(
            s,
            "d3d9.previous.dll" | "Addons/Runtime/ui.bin" | "Addons/Runtime/selection.json"
        )
        || s.strip_prefix("Addons/Licenses/")
            .and_then(|v| v.strip_suffix(".txt"))
            .is_some_and(simple)
        || s.strip_prefix("Addons/")
            .and_then(|v| v.strip_suffix("/addon.saved.ini"))
            .is_some_and(simple)
}
fn lock(root: &Path, name: &str) -> Result<File> {
    let mut opts = OpenOptions::new();
    opts.read(true).write(true).create(true).truncate(false);
    #[cfg(windows)]
    {
        use std::os::windows::fs::OpenOptionsExt;
        opts.share_mode(0);
    }
    let f = opts
        .open(path(root, name)?)
        .context("Another launcher operation may be running")?;
    #[cfg(unix)]
    f.try_lock()?;
    Ok(f)
}
pub fn ready(root: &Path) -> Result<()> {
    #[cfg(unix)]
    {
        let ps = std::process::Command::new("ps")
            .args(["-eo", "args="])
            .output()?;
        let args = String::from_utf8_lossy(&ps.stdout).to_ascii_lowercase();
        ensure!(
            ps.status.success()
                && !args.contains("dungeonrunners.exe")
                && !args.contains("dungeonrunners118.exe"),
            "Close running clients before installation"
        );
    }
    for name in [
        ".dr-client/transaction",
        ".dr-client/addon-removal.json",
        ".dr-client/graphics-transaction.json",
    ] {
        ensure!(
            !path(root, name)?.try_exists()?,
            "Finish recovery in the launcher first"
        );
    }
    #[cfg(windows)]
    {
        let exe = PathBuf::from(std::env::var_os("SystemRoot").context("Missing Windows folder")?)
            .join("System32/tasklist.exe");
        let res = std::process::Command::new(exe)
            .args(["/FO", "CSV", "/NH"])
            .output()?;
        ensure!(
            res.status.success() && !res.stdout.is_empty(),
            "Cannot check running clients"
        );
        for line in String::from_utf8_lossy(&res.stdout).lines() {
            let name = line
                .split(',')
                .next()
                .unwrap_or_default()
                .trim_matches('"')
                .to_ascii_lowercase();
            ensure!(
                !matches!(
                    name.as_str(),
                    "dungeonrunners.exe" | "dungeonrunners118.exe"
                ),
                "Close Dungeon Runners first"
            );
        }
    }
    Ok(())
}
pub fn acquire(root: &Path) -> Result<(File, File)> {
    ensure!(
        path(root, "DungeonRunners.exe")?.is_file(),
        "Game not found"
    );
    ready(root)?;
    let dir = path(root, ".dr-client")?;
    let owner = path(root, ".dr-client/owner")?;
    fs::create_dir_all(&dir)?;
    if !owner.try_exists()? {
        ensure!(
            fs::read_dir(&dir)?.next().is_none(),
            "Unknown launcher data"
        );
        write(&owner, OWNER.as_bytes(), false)?;
    }
    ensure!(read(&owner, 128)? == OWNER.as_bytes(), "Unknown owner");
    let guards = (
        lock(root, ".dr-client/update.lock")?,
        lock(root, ".dr-client/addon-script.lock")?,
    );
    ready(root)?;
    recover(root)?;
    Ok(guards)
}
fn before_after(v: &Value) -> Result<Option<String>> {
    if v.is_null() {
        return Ok(None);
    }
    Ok(Some(
        v.as_str()
            .filter(|s| valid_hash(s))
            .context("Invalid journal hash")?
            .to_owned(),
    ))
}
pub fn recover(root: &Path) -> Result<()> {
    let journal = path(root, JOURNAL)?;
    if !journal.try_exists()? {
        return Ok(());
    }
    let raw = read(&journal, 131072)?;
    let j = parse(&raw)?;
    let id = j["id"]
        .as_str()
        .filter(|s| s.len() == 32 && s.bytes().all(|b| b.is_ascii_hexdigit()))
        .context("Invalid transaction")?;
    let done = j["committed"].as_bool().context("Invalid commit state")?;
    let backup = path(root, &format!(".dr-client/android-addon-backups/{id}"))?;
    let files = j["files"]
        .as_array()
        .filter(|v| (1..=160).contains(&v.len()))
        .context("Invalid transaction length")?;
    let mut seen = HashSet::new();
    let mut plan = vec![];
    for f in files {
        let rel = f["path"].as_str().context("Missing path")?;
        ensure!(
            allowed(rel) && seen.insert(key(rel)?),
            "Invalid recovery target"
        );
        let before = before_after(&f["before"])?;
        let after = before_after(&f["after"])?;
        ensure!(
            after.is_some()
                || before.is_some() && (definition(rel) || rel == "Addons/Runtime/selection.json"),
            "Invalid deletion"
        );
        if done {
            continue;
        }
        let dest = path(root, rel)?;
        let now = current(&dest)?;
        ensure!(
            now == before || now == after,
            "File changed during recovery"
        );
        if before.is_some() {
            ensure!(current(&path(&backup, rel)?)? == before, "Invalid backup");
        }
        plan.push((rel, before, after));
    }
    for (rel, before, after) in plan.into_iter().rev() {
        let dest = path(root, rel)?;
        let now = current(&dest)?;
        if now == before {
            continue;
        }
        ensure!(now == after, "File changed during recovery");
        if let Some(ref hash) = before {
            let b = read(&path(&backup, rel)?, MAX)?;
            ensure!(digest(&b) == *hash, "Backup changed");
            write(&dest, &b, now.is_some())?;
        } else {
            fs::remove_file(&dest)?;
        }
        ensure!(current(&dest)? == before, "Recovery verification failed");
    }
    ensure!(read(&journal, 131072)? == raw, "Journal changed");
    let receipt = path(
        &backup,
        if done {
            "installed.json"
        } else {
            "restored.json"
        },
    )?;
    if receipt.try_exists()? {
        ensure!(read(&receipt, 131072)? == raw, "Receipt conflict");
    } else {
        write(&receipt, &raw, false)?;
    }
    fs::remove_file(journal)?;
    Ok(())
}
pub fn apply(
    root: &Path,
    updates: Vec<(String, Vec<u8>)>,
    loader: Option<String>,
) -> Result<usize> {
    let base = path(root, ".dr-client/android-addon-backups")?;
    fs::create_dir_all(&base)?;
    let dir = tempfile::tempdir_in(&base)?;
    let id = digest(dir.path().to_string_lossy().as_bytes())[..32].to_owned();
    let backup = path(&base, &id)?;
    let mut entries = vec![];
    let mut pending = vec![];
    for (name, data) in updates {
        ensure!(allowed(&name) && data.len() as u64 <= MAX, "Invalid target");
        let dest = path(root, &name)?;
        let before = current(&dest)?;
        let after = digest(&data);
        if before.is_some()
            && (definition(&name)
                || name.starts_with("Addons/Licenses/")
                || before.as_ref() == Some(&after))
        {
            continue;
        }
        if let Some(ref h) = before {
            let old = read(&dest, MAX)?;
            ensure!(digest(&old) == *h, "File changed");
            write(&path(dir.path(), &name)?, &old, false)?;
        }
        entries.push(json!({"path":name,"before":before,"after":after}));
        pending.push((name, data, before, after));
    }
    if pending.is_empty() {
        return Ok(0);
    }
    ensure!(
        pending.len() <= 160 && current(&path(root, "d3d9.dll")?)? == loader,
        "Loader changed or too many changes"
    );
    ready(root)?;
    ensure!(!backup.try_exists()?, "Backup conflict");
    fs::rename(dir.path(), &backup)?;
    let mut j = json!({"id":id,"committed":false,"files":entries});
    let file = path(root, JOURNAL)?;
    write(&file, &serde_json::to_vec(&j)?, false)?;
    let result = (|| -> Result<()> {
        for (rel, b, before, _) in &pending {
            ready(root)?;
            let p = path(root, rel)?;
            ensure!(current(&p)? == *before, "File changed during installation");
            write(&p, b, before.is_some())?;
        }
        for (rel, _, _, after) in &pending {
            ensure!(
                current(&path(root, rel)?)?.as_ref() == Some(after),
                "Verification failed"
            );
        }
        j["committed"] = json!(true);
        write(&file, &serde_json::to_vec(&j)?, true)?;
        Ok(())
    })();
    recover(root)?;
    result?;
    Ok(pending.len())
}
