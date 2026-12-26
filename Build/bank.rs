use crate::{
    catalog::write_file,
    definitions::{norm, Node},
};
use anyhow::{ensure, Result};
use regex::Regex;
use serde_json::{json, Value};
use sha2::{Digest, Sha256};
use std::{
    collections::{BTreeMap, HashMap},
    fmt::Write,
    fs,
    path::Path,
    sync::LazyLock,
};

type Nodes<'a> = BTreeMap<String, &'a Node>;
fn description(n: &Node) -> bool {
    matches!(
        n.name.to_ascii_lowercase().as_str(),
        "description" | "descriptione"
    )
}
fn register<'a>(nodes: &mut Nodes<'a>, n: &'a Node, k: String) {
    for c in n.children.iter().filter(|c| !description(c)) {
        register(nodes, c, format!("{k}.{}", c.name.to_lowercase()));
    }
    nodes.insert(k, n);
}
fn material(k: &str) -> u8 {
    match k {
        "scale" | "plate" | "crystal" | "xheavy" | "xxheavy" | "xxxheavy" => 0,
        "leather" | "chain" | "splint" | "light" | "medium" | "heavy" => 1,
        "cloth" | "padded" | "ghost" | "xlight" | "xxlight" | "xxxlight" => 2,
        _ => 3,
    }
}
fn armor_role(chain: &[String]) -> u8 {
    static PALETTE: LazyLock<Regex> = LazyLock::new(|| {
        Regex::new(
            r"^items\.pal\.(fighter|ranger|mage)(?:body|helm|shoulders|gloves|boots|shield)pal\.",
        )
        .unwrap()
    });
    static CLASS: LazyLock<Regex> = LazyLock::new(|| {
        Regex::new(r"^base(?:armor|helm|gloves|boots|shoulders|shield)classes\.(\w+)$").unwrap()
    });
    for k in chain {
        if let Some(m) = PALETTE.captures(k) {
            return match &m[1] {
                "fighter" => 0,
                "ranger" => 1,
                _ => 2,
            };
        }
    }
    chain
        .iter()
        .filter_map(|k| CLASS.captures(k))
        .map(|m| material(&m[1]))
        .find(|&r| r != 3)
        .unwrap_or(3)
}
fn family(chain: &[String], visual: &str, role: &mut u8) -> String {
    static BASE: LazyLock<Regex> = LazyLock::new(|| {
        Regex::new(r"\.((cloth|ghost|padded|leather|chain|splint|scale|plate|crystal)(?:mythic|unique)?)(?:armor|helm|shoulders?|gloves?|boots?)(\d+\w*)$").unwrap()
    });
    static SKIN: LazyLock<Regex> = LazyLock::new(|| {
        Regex::new(r"^((?:ghost|cloth|rubber)(?:mythic|unique)?)(?:armor|helm|shoulders?|gloves?|boots?)(\d+.*)$").unwrap()
    });
    for k in chain {
        if let Some(m) = BASE.captures(k) {
            if *role == 3 {
                *role = material(&m[2]);
            }
            return format!("{}_{}", &m[1], &m[3]);
        }
    }
    let Some(m) = SKIN.captures(visual.strip_prefix("object_visual:").unwrap_or(visual)) else {
        return String::new();
    };
    let mut s = format!("{}_{}", &m[1], &m[2]);
    if s == "ghost_3" {
        s.push_str(if chain.iter().any(|k| k.ends_with(".prebuiltmythic001")) {
            "_death"
        } else {
            "_horror"
        });
    }
    s
}
fn item(nodes: &Nodes, path: &str) -> Result<Option<Value>> {
    let mut props = HashMap::new();
    let mut chain = vec![];
    let mut key = path.to_string();
    loop {
        ensure!(chain.len() < 32, "Cyclic item inheritance {key}");
        chain.push(key.clone());
        let Some(n) = nodes.get(&key) else { break };
        if let Some(desc) = n.children.iter().find(|c| description(c)) {
            for (k, v) in desc.props.iter().rev() {
                props.entry(k.to_lowercase()).or_insert(v.as_str());
            }
        }
        if n.base.is_empty() {
            break;
        }
        key = norm(&n.base).to_lowercase();
    }
    let get = |k: &str| props.get(k).copied().unwrap_or_default();
    let icon = get("inventoryicon").to_lowercase();
    if icon.is_empty()
        || !chain.iter().any(|x| {
            matches!(
                x.as_str(),
                "item" | "activeitem" | "weapon" | "meleeweapon" | "rangedweapon" | "armor"
            )
        })
    {
        return Ok(None);
    }
    let number = |k: &str| props.get(k).unwrap_or(&"0").parse::<i32>().ok();
    let (Some(slot), Some(width @ 1..=32), Some(height @ 1..=32)) = (
        number("slottype"),
        number("inventorywidth"),
        number("inventoryheight"),
    ) else {
        return Ok(None);
    };
    let has = |k: &str| chain.iter().any(|p| p == k);
    let weapon = get("weaponcategory").to_lowercase();
    let mut role = 3;
    let mut group = String::new();
    let (category, kind) = if has("basescroll") {
        (0, "0-scroll")
    } else if has("basepotion") {
        (0, "1-potion")
    } else if has("basequestitem") || get("quality").eq_ignore_ascii_case("QUEST") {
        (0, "2-quest")
    } else if matches!(slot, 3 | 4) {
        (1, "")
    } else if slot == 1 {
        (2, "")
    } else if !weapon.is_empty() {
        (
            if weapon.starts_with("2h") { 4 } else { 3 },
            weapon.as_str(),
        )
    } else if slot == 11 {
        role = armor_role(&chain);
        (3, "shield")
    } else if matches!(slot, 2 | 5..=8) {
        role = armor_role(&chain);
        group = family(&chain, &get("visual").to_lowercase(), &mut role);
        (5, "")
    } else {
        (6, "")
    };
    let label: String = get("label")
        .chars()
        .filter(|&c| c >= ' ' && c != '\x7f')
        .collect();
    Ok(Some(
        json!({"path":path,"icon":icon,"slot":slot,"width":width,"height":height,"category":category,"role":role,"family":group,"kind":kind,"label":label}),
    ))
}
pub fn write(game: &Path, out: &Path, roots: &[(String, Node)], entries: Vec<Value>) -> Result<()> {
    let mut nodes = Nodes::new();
    for (k, n) in roots {
        register(&mut nodes, n, k.clone());
    }
    let mut rows = vec![];
    let mut header = String::from(include_str!("bank_prefix.inc"));
    for k in nodes.keys() {
        if let Some(row) = item(&nodes, k)? {
            let fields = [
                "path", "icon", "family", "kind", "slot", "width", "height", "category", "role",
                "label",
            ]
            .map(|f| row[f].to_string());
            writeln!(header, "    {{{}}},", fields.join(","))?;
            rows.push(row);
        }
    }
    ensure!(rows.len() >= 500, "Incomplete bank catalog");
    header.push_str(include_str!("bank_suffix.inc"));
    let digest = Sha256::digest(fs::read(game.join("game.pki"))?);
    let provenance = json!({"pkiSha256":format!("{digest:x}"),"entries":entries});
    write_file(
        out,
        "bank_catalog.generated.h",
        header.replace("\r\n", "\n"),
    )?;
    write_file(
        out,
        "bank-catalog.json",
        serde_json::to_string_pretty(&rows)?,
    )?;
    write_file(
        out,
        "bank-catalog-provenance.json",
        serde_json::to_string_pretty(&provenance)?,
    )?;
    crate::trade::generate(&nodes, roots, &rows, out)?;
    crate::icons::generate(game, out)
}
