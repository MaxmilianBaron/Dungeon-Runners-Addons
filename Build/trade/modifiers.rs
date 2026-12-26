use super::*;
pub(super) fn modifier(
    nodes: &Nodes,
    n: &Node,
    path: &str,
    t: &mut Trade,
) -> Result<Option<Modifier>> {
    if key(&n.base) == "itemmodifier" && n.props.is_empty() && n.children.is_empty() {
        t.effects.insert(path.into(), String::new());
        return Ok(Some(Modifier {
            effect: Some(String::new()),
            ..Default::default()
        }));
    }
    let chain = ancestors(nodes, n);
    let mut complete = chain
        .iter()
        .any(|a| key(&a.base) == "itemattributemodifier");
    let mut fields = IndexMap::<String, (String, Fields)>::new();
    for a in chain.into_iter().filter_map(desc) {
        for c in &a.children {
            let pair = fields.entry(c.name.to_lowercase()).or_default();
            if c.base.is_empty() {
                pair.1.extend(props(nodes, c, false));
            } else {
                *pair = (key(&c.base), props(nodes, c, false));
            }
        }
    }
    let mut attrs = IndexSet::new();
    let mut parts = vec![];
    for (base, f) in fields.into_values() {
        let name = get(&f, "attribute");
        if name.is_empty() {
            complete = false;
        } else {
            attrs.insert(name.to_string());
            parts.push((base, f));
        }
    }
    if attrs.is_empty() && !complete {
        return Ok(None);
    }
    let mut label = attrs
        .iter()
        .map(|v| attribute(v))
        .collect::<Vec<_>>()
        .join(" + ");
    let shares = parts
        .iter()
        .map(|(_, f)| get(f, "value"))
        .collect::<BTreeSet<_>>();
    if shares.len() > 1 && !shares.contains("") {
        label = parts
            .iter()
            .map(|(_, f)| -> Result<_> {
                let val = get(f, "value").parse::<Decimal>()? * Decimal::from(100);
                Ok(format!(
                    "{} ({}%)",
                    attribute(&f["attribute"]),
                    val.normalize()
                ))
            })
            .collect::<Result<Vec<_>>>()?
            .join(" + ");
    }
    let effect = if complete {
        let mut ordered = parts
            .iter()
            .map(|(b, f)| (b, f.iter().collect::<Vec<_>>()))
            .collect::<Vec<_>>();
        ordered.sort();
        let hash = if ordered.is_empty() {
            String::new()
        } else {
            format!("{:x}", Sha256::digest(spaced(&json!(ordered)).as_bytes()))
        };
        t.effects.insert(path.into(), hash.clone());
        let block = parts
            .into_iter()
            .filter_map(|(_, f)| (f["attribute"] == "BLOCK").then_some(f))
            .collect::<Vec<_>>();
        if !block.is_empty() {
            t.blocks.insert(hash.clone(), block);
        }
        Some(hash)
    } else {
        None
    };
    Ok(Some(Modifier {
        attrs: attrs.into_iter().collect(),
        label,
        quality: quality(get(&props(nodes, n, true), "quality")),
        effect,
    }))
}
