mod modifiers;
mod output;
mod search;
use crate::{
    catalog::{ascii, write_file},
    definitions::{norm, Node},
};
use anyhow::{ensure, Context, Result};
use indexmap::{IndexMap, IndexSet};
use modifiers::modifier;
use output::emit;
use rust_decimal::Decimal;
use serde_json::{json, Value};
use sha2::{Digest, Sha256};
use std::{
    collections::{BTreeMap, BTreeSet, HashMap},
    fmt::Write,
    path::Path,
};
type Fields = BTreeMap<String, String>;
type Nodes<'a> = BTreeMap<String, &'a Node>;
type Recipe = (String, String, String, i32, i32, Vec<usize>, usize, bool);
type Group = (&'static str, Vec<(String, i32, i32, Option<String>)>);
#[derive(Default)]
struct Trade {
    recipes: BTreeSet<Recipe>,
    groups: IndexSet<Group>,
    fixed: IndexSet<Vec<String>>,
    effects: BTreeMap<String, String>,
    blocks: BTreeMap<String, Vec<Fields>>,
}
#[derive(Clone, PartialEq, Eq, Hash, Default)]
struct Modifier {
    attrs: Vec<String>,
    label: String,
    quality: usize,
    effect: Option<String>,
}
type Rolls = Vec<(Modifier, i32, i32)>;
const QUALITY: [&str; 9] = [
    "",
    "QUEST",
    "NORMAL",
    "SUPERIOR",
    "MAGICAL",
    "RARE",
    "UNIQUE",
    "COLLECTION",
    "MYTHIC",
];
fn quality(s: &str) -> usize {
    let v = s.to_uppercase();
    if v == "RELIC" {
        return 7;
    }
    if let Ok(i @ 0..=7) = v.parse::<usize>() {
        return i + 1;
    }
    QUALITY.iter().position(|&q| q == v).unwrap_or_default()
}
fn key(s: &str) -> String {
    norm(s).to_lowercase()
}
fn title(s: &str) -> String {
    let mut first = true;
    s.chars()
        .map(|c| {
            let v = if first {
                c.to_ascii_uppercase()
            } else {
                c.to_ascii_lowercase()
            };
            first = !c.is_ascii_alphabetic();
            v
        })
        .collect()
}
fn attribute(s: &str) -> String {
    match s {
        "SPEEDMOD" | "SPEED_MOD" => "Movement Speed %".into(),
        "SIZEMOD" | "SIZE_MOD" => "Character Size %".into(),
        _ => {
            if let Some(v) = s.strip_suffix("_MOD") {
                format!("{} %", title(&v.replace('_', " ")))
            } else {
                title(&s.strip_suffix("_BONUS").unwrap_or(s).replace('_', " "))
                    .replace("Hit Point", "Health")
            }
        }
    }
}
fn ancestors<'a>(nodes: &Nodes<'a>, n: &'a Node) -> Vec<&'a Node> {
    let mut out: Vec<&Node> = vec![];
    let mut cur = Some(n);
    while let Some(v) = cur {
        if out.len() == 32 || out.iter().any(|&p| std::ptr::eq(p, v)) {
            break;
        }
        out.push(v);
        cur = nodes.get(&key(&v.base)).copied();
    }
    out.reverse();
    out
}
fn desc(n: &Node) -> Option<&Node> {
    n.children.iter().find(|c| {
        matches!(
            c.name.to_lowercase().as_str(),
            "description" | "descriptione"
        )
    })
}
fn props(nodes: &Nodes, n: &Node, d: bool) -> Fields {
    let mut f = Fields::new();
    for a in ancestors(nodes, n) {
        if let Some(p) = if d { desc(a) } else { Some(a) } {
            f.extend(p.props.iter().map(|(k, v)| (k.to_lowercase(), v.clone())));
        }
    }
    f
}
fn get<'a>(f: &'a Fields, k: &str) -> &'a str {
    f.get(k).map(String::as_str).unwrap_or_default()
}
fn spaced(v: &Value) -> String {
    let mut quoted = false;
    let mut escaped = false;
    let mut s = String::new();
    for c in v.to_string().chars() {
        if !escaped && c == '"' {
            quoted = !quoted;
        }
        escaped = !escaped && c == '\\';
        s.push(c);
        if !quoted && matches!(c, ',' | ':') {
            s.push(' ');
        }
    }
    ascii(&s)
}
fn interval(f: &Fields) -> Option<(i32, i32)> {
    if f.get("chance")
        .map_or(Some(1.), |v| v.parse::<f64>().ok())?
        <= 0.
    {
        return None;
    }
    let l = f
        .get("minlevel")
        .map_or(Some(1), |v| v.parse().ok())?
        .max(1);
    let h = f
        .get("maxlevel")
        .filter(|s| !s.is_empty())
        .map_or(Some(100), |v| v.parse().ok())?
        .min(100);
    (l <= h).then_some((l, h))
}
type Mods = HashMap<String, Modifier>;
fn table(nodes: &Nodes, mods: &Mods, path: &str, chain: &[String]) -> Option<(Rolls, bool)> {
    if chain.len() >= 16 || chain.iter().any(|s| s == path) {
        return None;
    }
    let n = *nodes.get(path)?;
    let mut stack = chain.to_vec();
    stack.push(path.into());
    let children = ancestors(nodes, n)
        .into_iter()
        .rev()
        .find(|a| !a.children.is_empty())
        .map(|a| a.children.as_slice())
        .unwrap_or(std::slice::from_ref(n));
    let mut opts = IndexSet::new();
    let mut complete = true;
    for c in children {
        let f = props(nodes, c, false);
        let Some((lo, hi)) = interval(&f) else {
            continue;
        };
        let link = key(get(&f, "linkedgenerator"));
        if !link.is_empty() {
            if let Some((rolls, ok)) = table(nodes, mods, &link, &stack) {
                complete &= ok;
                for (m, a, b) in rolls {
                    if a <= hi && b >= lo {
                        opts.insert((m, a.max(lo), b.min(hi)));
                    }
                }
            } else {
                complete = false;
            }
        } else {
            let m = mods.get(&key(get(&f, "itemmodifier")))?;
            complete &= m.effect.is_some();
            opts.insert((m.clone(), lo, hi));
        }
    }
    (!opts.is_empty()).then(|| (opts.into_iter().collect(), complete))
}

fn numbered(k: &str, prefix: &str) -> bool {
    k.strip_prefix(prefix)
        .is_some_and(|s| !s.is_empty() && s.bytes().all(|b| b.is_ascii_digit()))
}
struct Generator<'a> {
    nodes: &'a Nodes<'a>,
    mods: Mods,
    paths: HashMap<*const Node, &'a str>,
    tables: HashMap<String, Option<(Rolls, bool)>>,
}
impl Generator<'_> {
    fn recipe(
        &mut self,
        t: &mut Trade,
        item: &str,
        n: Option<&Node>,
        fields: &Fields,
        lo: i32,
        hi: i32,
    ) {
        let node = self.nodes[item];
        let declared = quality(get(&props(self.nodes, node, true), "quality"));
        let mut fixed = IndexMap::new();
        for a in ancestors(self.nodes, node) {
            for c in &a.children {
                let name = c.name.to_lowercase();
                let path = self.paths.get(&(c as *const _)).copied();
                if numbered(&name, "mod") {
                    fixed.insert(name, path.map(String::from).unwrap_or_else(|| key(&c.base)));
                } else if let Some(p) = path.filter(|p| self.mods.contains_key(*p)) {
                    fixed.insert(p.to_string(), p.to_string());
                }
            }
        }
        let mut labels = IndexSet::new();
        let mut locked = vec![];
        let mut complete = true;
        let mut rarity = declared;
        let mut best = 0;
        for p in fixed.values() {
            if let Some(m) = self.mods.get(p) {
                if !m.label.is_empty() {
                    labels.insert(m.label.clone());
                }
                best = best.max(m.quality);
                complete &= m.effect.is_some();
                if let Some(e) = m.effect.as_ref().filter(|v| !v.is_empty()) {
                    locked.push(e.clone());
                }
            } else {
                complete = false;
            }
        }
        let flexible = matches!(declared, 0 | 2);
        if flexible && best != 0 {
            rarity = best;
        }
        let mut names = IndexSet::new();
        if !labels.is_empty() {
            names.insert(labels.into_iter().collect::<Vec<_>>().join(" · "));
        }
        if let Some(n) = n.filter(|_| flexible) {
            for a in ancestors(self.nodes, n).into_iter().rev() {
                let k = key(&a.base);
                if let Some((q, num)) = k
                    .strip_prefix("itemtimeline.")
                    .and_then(|v| v.rsplit_once("phase"))
                {
                    if numbered(num, "") && q.bytes().all(|c| c.is_ascii_alphanumeric()) {
                        rarity = rarity.max(quality(q));
                        break;
                    }
                }
            }
        }
        let mut slots = vec![];
        for (_, v) in fields
            .iter()
            .filter(|(k, v)| numbered(k, "itemmodgenerator") && !v.is_empty())
        {
            let p = key(v);
            let Some((options, supported)) = self
                .tables
                .entry(p.clone())
                .or_insert_with(|| table(self.nodes, &self.mods, &p, &[]))
            else {
                complete = false;
                continue;
            };
            complete &= *supported;
            let opts = options
                .iter()
                .filter(|(_, l, h)| *l <= hi && *h >= lo)
                .collect::<Vec<_>>();
            if opts.is_empty() {
                continue;
            }
            let attrs = opts
                .iter()
                .flat_map(|(m, _, _)| m.attrs.iter())
                .collect::<BTreeSet<_>>();
            let q = opts[0].0.quality;
            if q > 0 && opts.iter().all(|(m, _, _)| m.quality == q) {
                if flexible {
                    rarity = rarity.max(q);
                }
                if attrs.is_empty() {
                    continue;
                }
            }
            if attrs.is_empty() || opts.iter().any(|(m, _, _)| m.label.is_empty()) {
                complete = false;
                continue;
            }
            if opts.len() == 1 && opts[0].1 <= lo && opts[0].2 >= hi {
                let m = &opts[0].0;
                names.insert(m.label.clone());
                if let Some(e) = m.effect.as_ref().filter(|s| !s.is_empty()) {
                    locked.push(e.clone());
                }
                continue;
            }
            let (index, group) = if attrs.iter().all(|a| {
                matches!(
                    a.strip_suffix("_BONUS").unwrap_or(a),
                    "ENDURANCE"
                        | "STRENGTH"
                        | "AGILITY"
                        | "INTELLECT"
                        | "INTELLIGENCE"
                        | "DEXTERITY"
                )
            }) {
                (0, "Primary Stats")
            } else if attrs.iter().all(|a| a.contains("RESIST")) {
                (2, "Resistances")
            } else {
                (1, "Bonuses")
            };
            let mut choices = IndexSet::new();
            for (m, l, h) in &opts {
                let effect = if opts
                    .iter()
                    .any(|(x, _, _)| x.label == m.label && x.effect != m.effect)
                {
                    None
                } else {
                    m.effect.clone()
                };
                choices.insert((m.label.clone(), *l, *h, effect));
            }
            slots.push((
                index,
                t.groups
                    .insert_full((group, choices.into_iter().collect()))
                    .0
                    + 1,
            ));
        }
        if slots.len() <= 6 {
            slots.sort_by_key(|s| s.0);
            locked.sort();
            let id = t.fixed.insert_full(locked).0;
            t.recipes.insert((
                item.into(),
                title(QUALITY[rarity]),
                names.into_iter().collect::<Vec<_>>().join(" · "),
                lo,
                hi,
                slots.into_iter().map(|s| s.1).collect(),
                id,
                complete,
            ));
        }
    }
}
pub fn generate(
    nodes: &Nodes,
    roots: &[(String, Node)],
    items: &[Value],
    out: &Path,
) -> Result<()> {
    let mut t = Trade::default();
    t.fixed.insert(vec![]);
    let mut mods = Mods::new();
    let mut paths = HashMap::new();
    for (k, &n) in nodes {
        paths.insert(n as *const _, k.as_str());
        if let Some(m) = modifier(nodes, n, k, &mut t)? {
            mods.insert(k.clone(), m);
        }
    }
    let mut generator = Generator {
        nodes,
        mods,
        paths,
        tables: HashMap::new(),
    };
    let keys = items
        .iter()
        .map(|r| r["path"].as_str().unwrap())
        .collect::<BTreeSet<_>>();
    let mut stack = roots.iter().map(|(_, n)| n).collect::<Vec<_>>();
    while let Some(n) = stack.pop() {
        stack.extend(n.children.iter());
        if !n.props.iter().any(|(k, _)| {
            k.eq_ignore_ascii_case("item") || k.to_lowercase().starts_with("itemmodgenerator")
        }) {
            continue;
        }
        let f = props(nodes, n, false);
        let k = key(get(&f, "item"));
        if !keys.contains(k.as_str()) {
            continue;
        }
        if let Some((l, h)) = interval(&f) {
            generator.recipe(&mut t, &k, Some(n), &f, l, h);
        }
    }
    let covered = t
        .recipes
        .iter()
        .map(|r| r.0.clone())
        .collect::<BTreeSet<_>>();
    for &item in &keys {
        if !covered.contains(item) {
            generator.recipe(&mut t, item, None, &Fields::new(), 1, 100);
        }
    }
    emit(&t, nodes, &keys, items, out)
}
