//! Precompute the trade and collection search index from the same ordered tables as the client.
use super::*;

type Section = (&'static str, &'static str);
fn section(category: u64, role: u64, slot: u64, kind: &str) -> Section {
    let roles = ["Fighter", "Ranger", "Mage", "Other"];
    match category {
        0 => (
            "Other",
            match kind {
                "0-scroll" => "Scrolls",
                "1-potion" => "Potions",
                _ => "QuestItems",
            },
        ),
        1 => ("Jewelry", "Rings"),
        2 => ("Jewelry", "Amulets"),
        3 | 4 => match kind {
            "shield" => (roles[if role < 3 { role as usize } else { 0 }], "Shields"),
            "1hgun" => ("Ranger", "Pistols"),
            "1hcrossbow" | "2hcrossbow" => ("Ranger", "Crossbows"),
            "2hgun" => ("Ranger", "Shotguns"),
            "2hcannon" => ("Ranger", "Cannons"),
            "1hstaff" => ("Mage", "Wands"),
            "2hstaff" => ("Mage", "Staves"),
            _ => (
                "Fighter",
                if category == 3 {
                    "OneHanded"
                } else {
                    "TwoHanded"
                },
            ),
        },
        5 => (
            roles[role.min(3) as usize],
            match slot {
                5 => "Helmets",
                6 => "BodyArmor",
                8 => "Shoulders",
                2 => "Gloves",
                7 => "Boots",
                _ => return ("Other", "Other"),
            },
        ),
        _ => ("Other", "Other"),
    }
}

fn covered(r: &Recipe, prev: &Recipe, aliases: &HashMap<&str, &str>) -> bool {
    aliases.get(r.0.as_str()).copied().unwrap_or(&r.0)
        == aliases.get(prev.0.as_str()).copied().unwrap_or(&prev.0)
        && r.5 == prev.5
        && r.6 == prev.6
        && r.7 == prev.7
        && r.3 >= prev.3
        && r.4 <= prev.4
}

pub(super) fn generate(
    t: &Trade,
    items: &[Value],
    aliases: &HashMap<&str, &str>,
    out: &Path,
) -> Result<()> {
    let recipes: Vec<_> = t.recipes.iter().collect();
    let mut groups = BTreeMap::new();
    for (index, row) in items.iter().enumerate() {
        let text = |field: &str| row[field].as_str().context("Missing catalog string");
        let num = |field: &str| row[field].as_u64().context("Missing catalog number");
        let path = text("path")?;
        let name = text("label")?
            .to_ascii_lowercase()
            .replace(['/', '\\'], ".");
        let icon = text("icon")?;
        if name.is_empty() || icon.is_empty() {
            continue;
        }
        let slot = num("slot")?;
        let class = section(num("category")?, num("role")?, slot, text("kind")?);
        let start = recipes.partition_point(|r| r.0.as_str() < path);
        for (i, r) in recipes
            .iter()
            .enumerate()
            .skip(start)
            .take_while(|(_, r)| r.0 == path)
        {
            if !matches!(r.1.as_str(), "Unique" | "Mythic") {
                continue;
            }
            let key = (&r.1, name.clone(), icon, class, slot);
            let (_, _, variants) = groups
                .entry(key)
                .or_insert_with(|| (index, path, Vec::<usize>::new()));
            if !variants
                .iter()
                .any(|&old| covered(r, recipes[old], aliases))
            {
                variants.push(i);
            }
        }
    }
    let mut rows: Vec<_> = groups.into_iter().collect();
    rows.sort_by(|((ra, na, ..), (_, pa, _)), ((rb, nb, ..), (_, pb, _))| {
        (ra, na, pa).cmp(&(rb, nb, pb))
    });
    ensure!(!rows.is_empty(), "No trade catalog entries");
    let mut header = String::from("#pragma once\ninline constexpr unsigned CatalogRecipeIds[]={\n");
    let mut entries = String::new();
    let mut offset = 0;
    for ((_, name, _, (group, kind), _), (index, _, ids)) in rows {
        for id in &ids {
            write!(header, "{id},")?;
        }
        header.push('\n');
        writeln!(
            entries,
            "{{{index},{offset},{},{},{{CatalogGroup::{group},CatalogType::{kind}}}}},",
            ids.len(),
            json!(name)
        )?;
        offset += ids.len();
    }
    writeln!(
        header,
        "}};\ninline constexpr SearchRow SearchRows[]={{\n{entries}}};"
    )?;
    write_file(out, "trade_search.generated.h", header)
}
#[test]
fn classification() {
    assert_eq!(section(5, 2, 8, ""), ("Mage", "Shoulders"));
    assert_eq!(section(3, 3, 0, "shield"), ("Fighter", "Shields"));
    assert_eq!(section(4, 0, 0, "2hcrossbow"), ("Ranger", "Crossbows"));
    assert_eq!(section(5, 1, 1, ""), ("Other", "Other"));
}

#[test]
fn catalog_aliases_ranges_and_order() -> Result<()> {
    let dir = tempfile::tempdir()?;
    let item = |path: &str, label: &str| json!({"path":path,"label":label,"icon":"ring","category":1,"role":0,"slot":1,"kind":"ring"});
    let items = [
        item("a", "Z/Ring"),
        item("b", "Z\\Ring"),
        item("c", "Alpha"),
    ];
    let mut t = Trade::default();
    for (key, lo, hi) in [("a", 1, 10), ("b", 2, 9), ("b", 2, 11), ("c", 1, 2)] {
        t.recipes.insert((
            key.into(),
            "Mythic".into(),
            String::new(),
            lo,
            hi,
            vec![0; 6],
            1,
            true,
        ));
    }
    generate(&t, &items, &HashMap::from([("b", "a")]), dir.path())?;
    let header =
        std::fs::read_to_string(dir.path().join("trade_search.generated.h"))?.replace("\r\n", "\n");
    assert!(header.contains("3,\n0,2,\n"));
    assert!(header.contains("{2,0,1,\"alpha\","));
    assert!(header.contains("{0,1,2,\"z.ring\","));
    Ok(())
}
