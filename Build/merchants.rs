use crate::definitions::{norm, Node};
use anyhow::{bail, ensure, Context, Result};
use std::{collections::BTreeMap, fmt::Write, fs, path::Path};
#[derive(Default)]
pub struct Merchants(BTreeMap<String, (&'static str, u16)>);
fn collect<'a>(n: &'a Node, fields: &mut Vec<&'a (String, String)>) {
    fields.extend(&n.props);
    for c in &n.children {
        collect(c, fields);
    }
}
fn family(k: &str) -> Option<&'static str> {
    match k {
        "world.base.npc.sally" => Some("Sally"),
        "world.base.npc.sam" => Some("UniqueSam"),
        "world.base.npc.sammythic" => Some("MythicSam"),
        _ => None,
    }
}
impl Merchants {
    pub fn add(&mut self, path: &str, n: &Node) -> Result<()> {
        let key = norm(path).to_lowercase();
        if !key.contains(".npc.") {
            return Ok(());
        }
        let Some(mut kind) = family(&norm(&n.base).to_lowercase()).or_else(|| family(&key)) else {
            return Ok(());
        };
        let mut fields = vec![];
        collect(n, &mut fields);
        let mut offers = 0;
        if kind == "Sally" {
            if let Some((_, v)) = fields
                .into_iter()
                .find(|(k, _)| k.eq_ignore_ascii_case("itemgenerator"))
            {
                kind = match norm(v).to_lowercase().as_str() {
                    "merchantrandomig" => "NormalSally",
                    "questitemig.token" => "KcSally",
                    "mythicig" => "MythicSally",
                    _ => bail!("Unknown generator {v}"),
                };
            }
        } else {
            for (_, v) in fields
                .into_iter()
                .filter(|(k, _)| k.eq_ignore_ascii_case("quest"))
            {
                let path = norm(v);
                let quest = path
                    .rsplit('.')
                    .next()
                    .and_then(|s| s.get(4..))
                    .context("Invalid quest")?;
                let bit = [
                    "1HWeapon",
                    "2HWeapon",
                    "Shield",
                    "Body",
                    "Shoulders",
                    "Helm",
                    "Gloves",
                    "Boots",
                    "Jewelry",
                ]
                .iter()
                .position(|&s| s == quest)
                .context("Unknown category")?;
                offers |= 1 << bit;
            }
        }
        self.0.insert(key, (kind, offers));
        Ok(())
    }
    pub fn write(self, out: &Path) -> Result<()> {
        ensure!(
            self.0.len() == 151,
            "Unexpected merchant count {}",
            self.0.len()
        );
        let mut s = String::from("#pragma once\ninline constexpr Definition Definitions[] = {\n");
        for (k, (kind, offers)) in self.0 {
            writeln!(
                s,
                "    {{{}, Kind::{kind}, {offers}}},",
                serde_json::to_string(&k)?
            )?;
        }
        s.push_str("};\n");
        #[cfg(windows)]
        let s = s.replace('\n', "\r\n");
        fs::write(out.join("sally_sam_catalog.generated.h"), s)?;
        Ok(())
    }
}
