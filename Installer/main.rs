//! Standalone host executable. The in-game DLLs do not depend on it.
use addon_tools::{setup, verify};
use anyhow::{bail, Context, Result};
use std::{env, path::PathBuf};
const HELP:&str="addon-setup release BASE_ASSETS BUILD VERSION OUTPUT_DIRECTORY\naddon-setup package MANIFEST ARCHIVE OUTPUT_DIRECTORY\naddon-setup install GAME PACKAGE_DIRECTORY\naddon-setup update GAME\naddon-setup verify MANIFEST [--assets DIRECTORY] [--zip ARCHIVE] [--embedded MANIFEST] [--allow PATH]";
fn main() -> Result<()> {
    let mut args = env::args_os().skip(1);
    let mode = args.next();
    let paths: Vec<_> = args.map(PathBuf::from).collect();
    match (mode.as_deref().and_then(|v| v.to_str()), paths.as_slice()) {
        (Some("release"), [base, build, v, out]) => {
            addon_tools::legacy::release(base, build, v.to_str().context("Version")?, out)
        }
        (Some("package"), [manifest, archive, out]) => setup::package(manifest, archive, out),
        (Some("prepare"), [game, manifest, archive, output]) => {
            setup::prepare(game, manifest, archive, output)
        }
        (Some("install"), [game, pkg]) => setup::install(game, pkg),
        (Some("install"), [game]) => setup::install(
            game,
            env::current_exe()?.parent().context("Package location")?,
        ),
        (Some("update"), [game]) => setup::update(game),
        (Some("verify"), args) => verify::run(args),
        (Some("--help" | "-h"), []) => {
            println!("{HELP}");
            Ok(())
        }
        _ => bail!("{HELP}"),
    }
}
