use addon_tools::{package, profile, setup, skin, verify};
mod bank;
mod catalog;
mod critical;
mod definitions;
mod icons;
mod imports;
mod merchants;
#[cfg(test)]
#[path = "../Source/rules.rs"]
mod rules;
mod trade;
mod windows;
use anyhow::{bail, Result};
use std::{env, fs, path::PathBuf};
fn main() -> Result<()> {
    let mut args = env::args_os().skip(1);
    let command = args.next();
    let paths: Vec<_> = args.map(PathBuf::from).collect();
    match (
        command.as_deref().and_then(|s| s.to_str()),
        paths.as_slice(),
    ) {
        (Some("install"), [game, package]) => setup::install(game, package)?,
        (Some("update"), [game]) => setup::update(game)?,
        (Some("verify"), args) => verify::run(args)?,
        (Some("build"), [game, out]) => windows::build(game, out)?,
        (Some("https"), [out]) => windows::build_https(out)?,
        (Some("catalog"), [game, out]) => catalog::generate(game, out)?,
        (Some("definitions"), [game, out]) => definitions::export(game, out)?,
        (Some("index"), [file]) => package::export(file)?,
        (Some("icons"), [game, out]) => icons::generate(game, out)?,
        (Some("skin"), [root, out]) => skin::build(root, out)?,
        (Some("profile"), [source, out]) => fs::write(out, profile::generate(&fs::read(source)?)?)?,
        (Some("check-profile"), [source, out]) => {
            if fs::read_to_string(out)?.replace("\r\n", "\n")
                != profile::generate(&fs::read(source)?)?
            {
                bail!("Regenerate the client compatibility header.")
            }
        }
        (Some("imports"), [contract, file]) => {
            imports::validate(&fs::read(file)?, &fs::read(contract)?)?
        }
        _ => {
            bail!("Usage: addon-tools install GAME PACKAGE or update GAME or profile|check-profile PROFILE HEADER or imports CONTRACT DLL or skin|icons|catalog|definitions|build GAME OUTPUT or https OUTPUT or index PKI or verify MANIFEST [--assets DIR] [--zip FILE]")
        }
    }
    Ok(())
}
#[cfg(test)]
#[path = "../Installer/recovery_tests.rs"]
mod recovery_tests;
