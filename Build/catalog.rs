use crate::{
    critical,
    definitions::{norm, read, Node},
    package::INDEX_HASH,
};
use anyhow::Result;
use serde_json::{json, Value};
use std::{
    collections::{BTreeMap, BTreeSet},
    fmt::Write,
    fs,
    path::Path,
};

fn label<'a>(roots: &'a BTreeMap<String, Node>, path: &'a str, name: &str) -> Option<String> {
    let mut eligible = path.starts_with("skills.")
        || path.starts_with("items.procs.")
        || path.contains(".skills.");
    let mut current = path.to_owned();
    let mut label = None;
    let mut seen = BTreeSet::new();
    while let Some(n) = roots.get(&current) {
        if !seen.insert(current.clone()) {
            break;
        }
        if seen.len() <= 32 && label.is_none() {
            label = n
                .child("description")
                .and_then(|d| d.prop("Label"))
                .filter(|v| !v.is_empty())
                .map(String::from);
        }
        current = norm(&n.base).to_lowercase();
        eligible |= matches!(
            current.as_str(),
            "activeskill" | "passiveskill" | "procmodifier"
        );
    }
    eligible.then(|| {
        label.unwrap_or_else(|| {
            let mut s = String::new();
            let mut prev = false;
            for c in name.rsplit('.').next().unwrap_or_default().chars() {
                if prev && c.is_ascii_uppercase() {
                    s.push(' ');
                }
                s.push(if c == '_' { ' ' } else { c });
                prev = c.is_ascii_lowercase() || c.is_ascii_digit();
            }
            s
        })
    })
}
fn family(s: &str) -> String {
    for prefix in ["dungeon", "d", "elite", "epic"] {
        if let Some((id, _)) = s.strip_prefix(prefix).and_then(|t| t.split_once('_')) {
            if id.len() == 2 && id.bytes().all(|c| c.is_ascii_digit()) {
                return format!("{}{id}", if prefix == "d" { "dungeon" } else { prefix });
            }
        }
    }
    if let Some((stem, num)) = s.rsplit_once("_level") {
        if !num.is_empty() && num.bytes().all(|c| c.is_ascii_digit()) {
            return stem.into();
        }
    }
    s.into()
}
pub fn generate(game: &Path, out: &Path) -> Result<()> {
    let mut entries = vec![];
    let mut roots = BTreeMap::new();
    let mut names = json!({});
    let mut zones = json!({});
    let hash = read(game, true, |e, n, info| {
        entries.push(info);
        if e.kind == 13 {
            let name = norm(&e.name);
            let key = name.to_lowercase();
            names[&key] = json!(name);
            roots.insert(key, n);
        } else {
            let key = e.name.to_lowercase();
            let dungeon = n
                .prop("Private")
                .unwrap_or_default()
                .eq_ignore_ascii_case("true")
                && n.prop("PVPType").unwrap_or("0") == "0";
            zones[&key] = json!({"family":if dungeon{family(&key)}else{String::new()},"label":n.prop("Label").unwrap_or(&e.name)});
        }
        Ok(())
    })?;
    let mut labels = json!({});
    for (k, v) in names.as_object().unwrap() {
        if let Some(s) = label(&roots, k, v.as_str().unwrap()) {
            labels[k] = json!(s);
        }
    }
    let originals = zones.clone();
    for zone in zones.as_object_mut().unwrap().values_mut() {
        let f = zone["family"].as_str().unwrap();
        zone["title"] = ["_level01", "_intro"]
            .iter()
            .find_map(|s| originals.get(format!("{f}{s}")))
            .unwrap_or(zone)["label"]
            .clone();
    }
    let result = json!({"labels":labels,"critical":critical::catalog(&roots)?,"pkiSha1":INDEX_HASH,"entries":entries,"zones":zones,"combinedStoredSha256":hash});
    fs::create_dir_all(out)?;
    write_file(
        out,
        "native-catalog-provenance.json",
        serde_json::to_string_pretty(&result)?,
    )?;
    write_file(out, "native_catalog.generated.h", header(&result)?)?;
    println!(
        "Generated {} labels from {} verified PKI entries",
        labels.as_object().unwrap().len(),
        entries.len()
    );
    Ok(())
}
pub fn ascii(s: &str) -> String {
    let mut out = String::new();
    for c in s.encode_utf16() {
        if c < 127 {
            out.push(c as u8 as char);
        } else {
            write!(out, "\\u{c:04x}").unwrap();
        }
    }
    out
}
pub fn write_file(out: &Path, name: &str, s: String) -> Result<()> {
    let text = ascii(&s);
    #[cfg(windows)]
    let text = text.replace('\n', "\r\n");
    fs::write(out.join(name), text)?;
    Ok(())
}
fn sorted(v: &Value) -> BTreeMap<&str, &Value> {
    v.as_object()
        .unwrap()
        .iter()
        .map(|(k, v)| (k.as_str(), v))
        .collect()
}
fn header(r: &Value) -> Result<String> {
    let mut s=String::from("#pragma once\n#include <cstdint>\nstruct CatalogLabel { const char* path; const char* label; };\nstatic const CatalogLabel SkillLabels[] = {\n");
    for (k, v) in sorted(&r["labels"]) {
        writeln!(s, "    {{{}, {v}}},", json!(k))?;
    }
    s.push_str("};\nstruct CatalogCritical { const char* path; const char* element; int32_t multiplier; };\nstatic const CatalogCritical SkillCriticals[] = {\n");
    let components: Value = serde_json::from_str(include_str!("components.json"))?;
    for (k, v) in sorted(&r["critical"]) {
        let mut effects = BTreeSet::new();
        for e in v["effects"].as_array().unwrap() {
            let branch = e["path"]
                .as_str()
                .unwrap()
                .get(k.len() + 1..)
                .unwrap_or_default();
            let mut el = e["element"].as_str().unwrap().to_string();
            if let Some(map) = components[k].as_object() {
                for (prefix, tag) in map {
                    if branch == prefix || branch.starts_with(&format!("{prefix}.")) {
                        el.push(' ');
                        el.push_str(tag.as_str().unwrap());
                        break;
                    }
                }
            }
            effects.insert((el, e["fixed"].as_u64().unwrap()));
        }
        for (el, num) in effects {
            writeln!(s, "    {{{}, {}, {num}}},", json!(k), json!(el))?;
        }
    }
    s.push_str("};\nstruct CatalogZone { const char* key; const char* family; const char* title; };\nstatic const CatalogZone DungeonZones[] = {\n");
    for (k, v) in sorted(&r["zones"]) {
        writeln!(s, "    {{{}, {}, {}}},", json!(k), v["family"], v["title"])?;
    }
    s.push_str("};\nstruct CatalogRange { uint64_t offset; uint32_t length; };\nstatic const CatalogRange SkillRanges[] = {\n");
    for e in r["entries"].as_array().unwrap() {
        writeln!(
            s,
            "    {{{}ULL, {}U}},",
            e["package_offset"], e["stored_size"]
        )?;
    }
    writeln!(s,"}};\nstatic const char* CatalogPkiSha1 = \"{INDEX_HASH}\";\nstatic const char* CatalogPayloadSha256 = {};",r["combinedStoredSha256"])?;
    Ok(s)
}
