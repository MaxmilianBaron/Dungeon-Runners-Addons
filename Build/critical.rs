use crate::definitions::{norm, Node};
use anyhow::{ensure, Result};
use serde_json::{json, Value};
use std::collections::{BTreeMap, HashSet};

type Roots = BTreeMap<String, Node>;
fn resolve(roots: &Roots, key: &str, stack: &mut HashSet<String>) -> Result<Option<Node>> {
    ensure!(
        stack.len() < 64 && stack.insert(key.into()),
        "Invalid inheritance {key}"
    );
    let result = if let Some(n) = roots.get(key) {
        Some(merge(roots, n, None, stack, 0)?)
    } else if let Some((parent, child)) = key.rsplit_once('.') {
        resolve(roots, parent, stack)?.and_then(|n| n.child(child).cloned())
    } else {
        Some(Node {
            base: key.into(),
            ..Node::default()
        })
    };
    stack.remove(key);
    Ok(result)
}
fn merge(
    roots: &Roots,
    n: &Node,
    inherited: Option<Node>,
    stack: &mut HashSet<String>,
    depth: usize,
) -> Result<Node> {
    ensure!(depth <= 64, "Nested effect depth exceeded");
    let mut out = if n.base.is_empty() {
        inherited
    } else {
        resolve(roots, &norm(&n.base).to_lowercase(), stack)?
    }
    .unwrap_or_else(|| Node {
        base: norm(&n.base).to_lowercase(),
        ..Node::default()
    });
    out.name = n.name.clone();
    out.props
        .extend(n.props.iter().map(|(k, v)| (k.to_lowercase(), v.clone())));
    for child in &n.children {
        if let Some(i) = out
            .children
            .iter()
            .position(|c| child.name != "*" && c.name.eq_ignore_ascii_case(&child.name))
        {
            let prev = std::mem::take(&mut out.children[i]);
            out.children[i] = merge(roots, child, Some(prev), stack, depth + 1)?;
        } else {
            out.children
                .push(merge(roots, child, None, stack, depth + 1)?);
        }
    }
    Ok(out)
}
fn visit(n: &Node, path: &str, rows: &mut Vec<Value>) -> Result<()> {
    if n.base == "spelldamageeffect" {
        let m = n.prop("criticalchance").unwrap_or("0").parse::<f64>()?;
        ensure!((0.0..=100.0).contains(&m), "Invalid multiplier {path}");
        let mut el = n
            .prop("damagetype")
            .unwrap_or("CRUSHING")
            .to_ascii_lowercase();
        if let Some(c) = el.get_mut(..1) {
            c.make_ascii_uppercase();
        }
        rows.push(json!({"path":path,"multiplier":m,"fixed":(m*256.).ceil()as u32,"element":el}));
    }
    for (i, c) in n.children.iter().enumerate() {
        let key = if c.name == "*" {
            format!("*{i}")
        } else {
            c.name.clone()
        };
        visit(c, &format!("{path}.{key}"), rows)?;
    }
    Ok(())
}
pub fn catalog(roots: &Roots) -> Result<Value> {
    let mut out = json!({});
    for key in roots
        .keys()
        .filter(|s| s.starts_with("skills.generic.") && !s.contains(".base."))
    {
        let Some(root) = resolve(roots, key, &mut HashSet::new())? else {
            continue;
        };
        if !matches!(root.base.as_str(), "activeskill" | "passiveskill") {
            continue;
        }
        let Some(label) = root
            .child("description")
            .and_then(|c| c.prop("label"))
            .filter(|s| !s.is_empty())
        else {
            continue;
        };
        let mut rows = vec![];
        visit(&root, key, &mut rows)?;
        if !rows.is_empty() {
            out[key] = json!({"label":label,"effects":rows});
        }
    }
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn override_and_cycle() {
        let mut roots = Roots::new();
        roots.insert("a".into(),crate::definitions::parse("A extends ActiveSkill { Description { Label=\"base\"; } Damage extends SpellDamageEffect { CriticalChance=1; } }").unwrap());
        roots.insert(
            "skills.generic.b".into(),
            crate::definitions::parse("B extends A { Damage { CriticalChance=1.001; } }").unwrap(),
        );
        let v = catalog(&roots).unwrap();
        assert_eq!(v["skills.generic.b"]["effects"][0]["fixed"], 257);
        roots.get_mut("a").unwrap().base = "skills.generic.b".into();
        assert!(catalog(&roots).is_err());
    }
}
