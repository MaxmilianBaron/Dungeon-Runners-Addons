//! Exercise the actual standalone installers in disposable directories.
use anyhow::{ensure, Result};
use serde_json::json;
use sha2::{Digest, Sha256};
use std::{fs, path::Path, process::Command};

fn unpack(platform: &str, name: &str) -> Result<tempfile::TempDir> {
    let base = std::env::var_os("ADDON_LEGACY_ASSETS")
        .map(std::path::PathBuf::from)
        .unwrap_or_else(|| std::path::PathBuf::from(".build/v8430/assets"));
    let dir = tempfile::tempdir()?;
    let output = dir.path().join(name);
    fs::create_dir_all(output.parent().unwrap())?;
    fs::write(output, addon_tools::legacy::adapter(&base, platform, name)?)?;
    Ok(dir)
}
fn exercise(
    target: &str,
    mut invoke: impl FnMut(&Path) -> Result<std::process::Output>,
) -> Result<()> {
    let digest = |data: &[u8]| format!("{:x}", Sha256::digest(data));
    for (committed, edited) in [(false, false), (true, false), (false, true)] {
        let temp = tempfile::Builder::new()
            .prefix("addon recovery ")
            .tempdir()?;
        let game = temp.path();
        let id = "0123456789abcdef0123456789abcdef";
        let backup = game.join(".dr-client/android-addon-backups").join(id);
        let file = game.join(target);
        let original = backup.join(target);
        fs::create_dir_all(file.parent().unwrap())?;
        fs::create_dir_all(original.parent().unwrap())?;
        fs::write(&original, b"old")?;
        fs::write(&file, if edited { "edited" } else { "new" })?;
        let journal = game.join(".dr-client/android-addon-install.json");
        fs::write(&journal,json!({"id":id,"committed":committed,"files":[{"path":target,"before":digest(b"old"),"after":digest(b"new")}]}).to_string())?;
        let result = invoke(game)?;
        let msg = String::from_utf8_lossy(&result.stderr);
        ensure!(
            result.status.success() != edited,
            "Unexpected status {:?} {msg}",
            result.status
        );
        if edited {
            ensure!(msg.contains("changed during recovery"), "{msg}");
            assert!(journal.exists());
            assert_eq!(fs::read(&file)?, b"edited");
            assert_eq!(fs::read(original)?, b"old");
        } else {
            assert!(!journal.exists());
            assert!(backup
                .join(if committed {
                    "installed.json"
                } else {
                    "restored.json"
                })
                .is_file());
            assert_eq!(fs::read(&file)?, if committed { b"new" } else { b"old" });
            #[cfg(unix)]
            if !committed {
                use std::os::unix::fs::PermissionsExt;
                assert_ne!(file.metadata()?.permissions().mode() & 0o100, 0);
            }
        }
    }
    Ok(())
}
#[cfg(windows)]
#[test]
fn windows_installer() -> Result<()> {
    let fixture = unpack("", "Install.ps1")?;
    let mut shells = Vec::new();
    if Command::new("pwsh.exe").arg("-Version").output().is_ok() {
        shells.push("pwsh.exe");
    }
    if shells.is_empty() || std::env::var_os("ADDON_TEST_PS5").is_some() {
        shells.push("powershell.exe");
    }
    for shell in shells {
        exercise("Addons/Runtime/Addons.dll", |game| {
            let mut command = Command::new(shell);
            // Windows PowerShell must discover its own modules when launched from pwsh.
            if shell == "powershell.exe" {
                command.env_remove("PSModulePath");
            }
            Ok(command
                .current_dir(fixture.path())
                .env("FIXTURE_GAME", game)
                .args(["-NonInteractive", "-NoProfile", "-Command",
                    "$ErrorActionPreference='Stop'; . ./Install.ps1; Restore-AddonTransaction $env:FIXTURE_GAME"])
                .output()?)
        })?;
    }
    Ok(())
}
#[test]
fn linux_installer() -> Result<()> {
    let fixture = unpack("-Linux", "Addons/Update.sh")?;
    exercise("Addons/Update.sh", |game| {
        Ok(Command::new(if cfg!(windows){"python"}else{"python3"}).current_dir(fixture.path()).args(["-B","-c",r#"
from pathlib import Path
import sys
body=Path('Addons/Update.sh').read_text(encoding='utf-8').split("<<'PYTHON'\n",1)[1].rsplit('\nPYTHON',1)[0]
scope={'__name__':'fixture'}
exec(compile(body,'Addons/Update.sh','exec'),scope)
scope['recover_addons'](Path(sys.argv[1]))
"#]).arg(game).output()?)
    })
}
#[cfg(target_os = "macos")]
#[test]
fn mac_installer() -> Result<()> {
    use std::{io::Write, process::Stdio};
    let fixture = unpack("-Mac", "Addons/Update.command")?;
    let text = fs::read_to_string(fixture.path().join("Addons/Update.command"))?;
    let body = text
        .split_once("<<'JAVASCRIPT'\n")
        .unwrap()
        .1
        .rsplit_once("\nJAVASCRIPT")
        .unwrap()
        .0;
    exercise("Addons/Update.sh", |game| {
        let mut child = Command::new("/usr/bin/osascript")
            .args(["-l", "JavaScript", "-"])
            .arg(game)
            .stdin(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()?;
        let mut stdin = child.stdin.take().unwrap();
        stdin.write_all(body.as_bytes())?;
        stdin.write_all(b"\nfunction run(argv){var lock=addonLock(safePath(argv[0],'.dr-client'),'update.lock');try{recoverAddons(argv[0]);}finally{lock.closeFile;}}\n")?;
        drop(stdin);
        Ok(child.wait_with_output()?)
    })
}
