use super::*;
use serde_json::json;
use std::collections::HashMap;
#[test]
fn hostile_paths_and_manifests() -> Result<()> {
    for name in [
        "../bad",
        "Addons/../../bad",
        "Addons/bad:/addon.ini",
        "C:/test",
        "Addons/NUL/addon.ini",
    ] {
        assert!(path(Path::new("."), name).is_err());
    }
    let mut m = json!({"version":"1","schema":1,"platform":PLATFORM.0,"files":[]});
    for p in REQUIRED.iter().chain(PLATFORM.3) {
        m["files"]
            .as_array_mut()
            .unwrap()
            .push(json!({"path":p,"sha256":digest(b"")}));
    }
    files(&m)?;
    let duplicate = m["files"][0].clone();
    m["files"].as_array_mut().unwrap().push(duplicate);
    assert!(files(&m).is_err());
    assert!(parse(br#"{"schema":1,"schema":2}"#).is_err());
    Ok(())
}
#[test]
fn transaction_recovery() -> Result<()> {
    for (done, edited) in [(true, false), (false, false), (false, true)] {
        let temp = tempfile::tempdir()?;
        let root = temp.path();
        let id = "1234567890abcdef1234567890abcdef";
        let dir = root.join(".dr-client/android-addon-backups").join(id);
        fs::create_dir_all(&dir)?;
        let j = root.join(".dr-client/android-addon-install.json");
        let file = root.join(LOADER);
        fs::write(&file, if edited { "edited" } else { "new" })?;
        fs::write(dir.join(LOADER), "old")?;
        fs::write(&j,json!({"id":id,"committed":done,"files":[{"path":LOADER,"before":digest(b"old"),"after":digest(b"new")}]}).to_string())?;
        assert_eq!(recover(root).is_err(), edited);
        assert_eq!(
            fs::read_to_string(file)?,
            if edited {
                "edited"
            } else if done {
                "new"
            } else {
                "old"
            }
        );
        assert_eq!(j.exists(), edited);
        if !edited {
            assert!(dir
                .join(if done {
                    "installed.json"
                } else {
                    "restored.json"
                })
                .exists());
        }
    }
    Ok(())
}
#[test]
#[ignore = "Requires a supported local game data directory"]
fn install_and_update() -> Result<()> {
    let source =
        std::path::PathBuf::from(std::env::var_os("ADDON_TEST_DATA").context("ADDON_TEST_DATA")?);
    let tmp = tempfile::tempdir()?;
    let game = &tmp.path().join("game folder");
    let pkg = &tmp.path().join("package");
    fs::create_dir_all(game.join("Addons/Runtime"))?;
    for p in ["game.pki", "game.pkg"] {
        fs::copy(source.join(p), game.join(p))?;
    }
    let exe = [23; 100];
    fs::write(game.join("DungeonRunners.exe"), exe)?;
    let cache = tempfile::tempdir()?;
    let (modern, legacy) = crate::skin::resources(game, cache.path())?;
    let mut metadata = parse(&fs::read(cache.path().join("ui-resources.json"))?)?;
    let mut payload = HashMap::new();
    let mut list = vec![];
    for (i, &p) in REQUIRED.iter().chain(PLATFORM.3).enumerate() {
        let b = if p == UI {
            serde_json::to_vec(&metadata)?
        } else {
            p.as_bytes().to_vec()
        };
        let asset = format!("file-{i}");
        list.push(json!({"path":p,"asset":asset,"sha256":digest(&b)}));
        let dest = pkg.join(p);
        fs::create_dir_all(dest.parent().unwrap())?;
        fs::write(dest, &b)?;
        payload.insert(asset, b);
    }
    let mut m = json!({"schema":1,"version":"1","platform":PLATFORM.0,"clients":[digest(&exe)],"loaders":[digest(LOADER.as_bytes())],"chainLoaders":[digest(b"graphics")],"files":list,"installerSha256":digest(b"installer")});
    fs::write(pkg.join(PLATFORM.1), m.to_string())?;
    fs::write(game.join(LOADER), "unknown")?;
    assert!(install(game, pkg).is_err());
    assert_eq!(fs::read(game.join(LOADER))?, b"unknown");
    fs::write(game.join(LOADER), "graphics")?;
    fs::write(
        game.join("Addons/Runtime/selection.json"),
        json!({"schema":1,"definitions":[REQUIRED[3]]}).to_string(),
    )?;
    install(game, pkg)?;
    assert_eq!(fs::read(game.join("d3d9.previous.dll"))?, b"graphics");
    assert_eq!(fs::read(game.join("Addons/Runtime/ui.bin"))?, modern);
    assert!(!game.join(REQUIRED[4]).exists());
    fs::write(game.join(REQUIRED[3]), "mine")?;
    let license = game.join("Addons/Licenses/LICENSE.txt");
    assert_eq!(fs::read(&license)?, LICENSES[0].1);
    fs::write(&license, "existing")?;
    install(game, pkg)?;
    let old = game.join("Addons/Runtime/Addons.dll");
    m["version"] = json!("2");
    m["files"][2]["sha256"] = json!(digest(b"second"));
    payload.insert("file-2".into(), b"second".to_vec());
    payload.insert("Install.ps1".into(), b"installer".to_vec());
    payload.insert(PLATFORM.2.into(), serde_json::to_vec(&m)?);
    let mut assets = vec![];
    for (name, b) in &payload {
        assets.push(json!({"name":name,"size":b.len(),"digest":format!("sha256:{}",digest(b)),"browser_download_url":format!("https://github.com/{REPO}/releases/download/v2/{name}")}));
    }
    let r = json!({"draft":false,"prerelease":false,"tag_name":"v2","assets":assets});
    let receive = |url: &str, _| Ok(payload[url.rsplit('/').next().unwrap()].clone());
    assert!(stage(game, &r, |url, n| if url.ends_with("/file-2") {
        Ok(b"wrong!".to_vec())
    } else {
        receive(url, n)
    })
    .is_err());
    assert_eq!(fs::read(&old)?, REQUIRED[2].as_bytes());
    stage(game, &r, receive)?;
    assert_eq!(fs::read(old)?, b"second");
    assert_eq!(fs::read(&license)?, b"existing");
    assert_eq!(fs::read(game.join(REQUIRED[3]))?, b"mine");
    metadata["entries"].as_array_mut().unwrap().retain(|v| {
        !matches!(
            v["name"].as_str(),
            Some("mapicon_wishingwell" | "Mystery_Wishing_Well_Icon")
        )
    });
    metadata["size"] = json!(legacy.len());
    metadata["sha256"] = json!(digest(&legacy));
    assert_eq!(super::cache(game, &metadata)?, legacy);
    Ok(())
}

#[cfg(windows)]
#[test]
#[ignore = "requires a local release archive and matching game data"]
fn archived_release_update() -> Result<()> {
    let source = std::path::PathBuf::from(std::env::var("ADDON_TEST_DATA")?);
    let release = std::path::PathBuf::from(std::env::var("ADDON_TEST_RELEASE")?);
    let metadata = parse(&fs::read(release.join("published-release.json"))?)?;
    let assets = release.join("assets");
    let temp = tempfile::tempdir()?;
    let game = temp.path();
    for file in ["DungeonRunners.exe", "game.pkg", "game.pki"] {
        fs::copy(source.join(file), game.join(file))?;
    }
    let mut fetched = Vec::new();
    let mut run = || -> Result<Vec<String>> {
        stage(game, &metadata, |url, limit| {
            let name = url.rsplit('/').next().unwrap();
            fetched.push(name.to_owned());
            read(&path(&assets, name)?, limit)
        })?;
        Ok(std::mem::take(&mut fetched))
    };
    assert!(run()?.contains(&"Addons.dll".to_owned()));
    let runtime = game.join("Addons/Runtime/Addons.dll");
    assert_eq!(fs::read(&runtime)?, fs::read(assets.join("Addons.dll"))?);
    assert_eq!(run()?, ["package.json", "Install.ps1"]);
    fs::write(&runtime, b"outdated")?;
    assert_eq!(run()?, ["package.json", "Install.ps1", "Addons.dll"]);
    assert_eq!(fs::read(runtime)?, fs::read(assets.join("Addons.dll"))?);
    Ok(())
}
