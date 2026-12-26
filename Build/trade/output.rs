use super::*;
fn raw(s: &str) -> Result<i64> {
    Ok((s.parse::<Decimal>()? * Decimal::from(256))
        .ceil()
        .to_string()
        .parse()?)
}
fn block(f: &Fields, l: i64, points: &[(i64, i64)], weight: i64) -> Result<i64> {
    let r = raw(&f["value"])?;
    if get(f, "overridetable").eq_ignore_ascii_case("true") {
        return Ok((r
            + (l - 1)
                * f.get("valueincrement")
                    .map(|v| raw(v))
                    .transpose()?
                    .unwrap_or_default())
            >> 8);
    }
    let current = l * 256;
    for w in points.windows(2) {
        let ((a, x), (b, y)) = (w[0], w[1]);
        if a <= current && current <= b {
            ensure!(b > a, "Invalid block curve");
            let frac = ((current - a) << 8) / (b - a);
            let value = x + (((y - x) * frac) >> 8);
            let rounded = (value >> 8) + i64::from(value & 255 >= 127);
            return Ok(((rounded * r * weight) >> 16).max(1));
        }
    }
    anyhow::bail!("Missing block curve level {l}")
}

fn csv<T: ToString>(v: &[T]) -> String {
    v.iter()
        .map(ToString::to_string)
        .collect::<Vec<_>>()
        .join(",")
}
pub(super) fn emit(
    t: &Trade,
    nodes: &Nodes,
    keys: &BTreeSet<&str>,
    items: &[Value],
    out: &Path,
) -> Result<()> {
    let mut s = include_str!("../trade_prefix.inc").replace("\r\n", "\n");
    let mut offsets = String::new();
    let mut index = 0;
    for (label, opts) in &t.groups {
        writeln!(offsets, "    {{{},{index},{}}},", json!(label), opts.len())?;
        for (text, lo, hi, effect) in opts {
            let e = effect
                .as_ref()
                .map(|e| json!(e).to_string())
                .unwrap_or_else(|| "nullptr".into());
            writeln!(s, "    {{{},{lo},{hi},{e}}},", json!(text))?;
        }
        index += opts.len();
    }
    s.push_str("};\ninline constexpr TradeRollGroup TradeRollGroups[] = {\n    {\"\",0,0},\n");
    s.push_str(&offsets);
    s.push_str("};\ninline constexpr TradeRollRecipe TradeRollRecipes[] = {\n");
    for (k, q, f, l, h, slots, id, ok) in &t.recipes {
        writeln!(
            s,
            "    {{{},{},{},{l},{h},{{{}}},{id},{ok}}},",
            json!(k),
            json!(q),
            json!(f),
            csv(slots)
        )?;
    }
    s.push_str("};\ninline constexpr const char* TradeFixedEffectIds[] = {\n    \"\",\n");
    let mut ranges = String::new();
    index = 1;
    for set in &t.fixed {
        writeln!(ranges, "    {{{index},{}}},", set.len())?;
        for e in set {
            writeln!(s, "    {},", json!(e))?;
        }
        index += set.len();
    }
    s.push_str("};\ninline constexpr TradeFixedEffects TradeFixedEffectSets[] = {\n");
    s.push_str(&ranges);
    s.push_str("};\ninline constexpr TradeModifierEffect TradeModifierEffects[] = {\n");
    for (p, e) in &t.effects {
        writeln!(s, "    {{{},{}}},", json!(p), json!(e))?;
    }
    s.push_str("};\ninline constexpr TradeItemAlias TradeItemAliases[] = {\n");
    let mut direct = HashMap::new();
    for &k in keys {
        let n = nodes[k];
        let parent = key(&n.base);
        if keys.contains(parent.as_str())
            && n.props.is_empty()
            && n.children.iter().all(|c| {
                matches!(
                    c.name.to_lowercase().as_str(),
                    "description" | "descriptione"
                ) && c.base.is_empty()
                    && c.props.is_empty()
                    && c.children.is_empty()
            })
        {
            direct.insert(k, parent);
        }
    }
    let mut aliases = BTreeSet::new();
    let mut canonical = HashMap::new();
    for &k in keys {
        let mut target = k;
        let mut seen = BTreeSet::new();
        while let Some(next) = direct.get(target) {
            if !seen.insert(target) {
                break;
            }
            target = next;
        }
        if target != k && !seen.contains(target) {
            aliases.insert(k);
            canonical.insert(k, target);
            writeln!(s, "    {{{},{}}},", json!(k), json!(target))?;
        }
    }
    search::generate(t, items, &canonical, out)?;
    let knobs = props(nodes, nodes["globalknobs"], false);
    let a = knobs["itemleveldeltaunique"].parse::<i64>()?;
    let b = knobs["itemleveldeltamythic"].parse::<i64>()?;
    let levels = [a, b]
        .into_iter()
        .flat_map(|d| (100..103).map(move |v| d + v))
        .collect::<Vec<_>>();
    let per = raw(&knobs["itemdefenseratingperlevel"])?;
    s.push_str("};\ninline constexpr TradeArmorRating TradeArmorRatings[] = {\n");
    for &k in keys {
        if aliases.contains(k)
            || !ancestors(nodes, nodes[k])
                .iter()
                .any(|p| key(&p.base) == "armor")
        {
            continue;
        }
        let m = props(nodes, nodes[k], true)
            .get("defenserating")
            .map(|v| raw(v))
            .transpose()?
            .unwrap_or_default();
        let ratings = levels
            .iter()
            .map(|l| (1 + ((per * l * m) >> 16)) & 65535)
            .collect::<Vec<_>>();
        writeln!(s, "    {{{},{{{}}}}},", json!(k), csv(&ratings))?;
    }
    s.push_str("};\ninline constexpr TradeBlockEffect TradeBlockEffects[] = {\n");
    let pool = "pooltables.blockmodpool";
    let points = nodes[pool]
        .children
        .iter()
        .map(|n| {
            let p = props(nodes, n, false);
            Ok((raw(&p["level"])?, raw(&p["value"])?))
        })
        .collect::<Result<Vec<_>>>()?;
    let mapping = nodes["pooltablemapping.shield"]
        .children
        .iter()
        .find(|c| key(&c.base) == pool)
        .context("Shield mapping")?;
    let weight = raw(&props(nodes, mapping, false)["value"])?;
    let mut ratings = std::collections::BTreeMap::new();
    for (e, attrs) in &t.blocks {
        let values = levels
            .iter()
            .map(|l| {
                attrs
                    .iter()
                    .map(|f| block(f, *l, &points, weight))
                    .sum::<Result<i64>>()
            })
            .collect::<Result<Vec<_>>>()?;
        writeln!(s, "    {{{},{{{}}}}},", json!(e), csv(&values))?;
        ratings.insert(e.as_str(), values);
    }
    s.push_str("};\nstruct TradeRuleRange { unsigned low, high; };\nstruct TradeRuleRoll { TradeRuleRange range; int block[3]; };\n");
    for (name, start) in [("Unique", 0), ("Mythic", 3)] {
        writeln!(s, "inline constexpr TradeRuleRoll Trade{name}Rules[] = {{")?;
        for (_, options) in &t.groups {
            for (_, lo, hi, effect) in options {
                let blocks = effect
                    .as_deref()
                    .and_then(|e| ratings.get(e))
                    .map(|v| csv(&v[start..start + 3]))
                    .unwrap_or_else(|| "0,0,0".into());
                writeln!(s, "    {{{{{lo},{hi}}},{{{blocks}}}}},")?;
            }
        }
        s.push_str("};\n");
    }
    writeln!(
        s,
        "inline constexpr int TradeUniqueLevelDelta={a}, TradeMythicLevelDelta={b};"
    )?;
    write_file(out, "trade_variants.generated.h", s)?;
    let groups = t.groups.iter().collect::<Vec<_>>();
    write_file(
        out,
        "trade-variants.json",
        spaced(&json!({"recipes":t.recipes,"groups":groups})),
    )?;
    println!(
        "Indexed {} authored Trade Auction variants",
        t.recipes.len()
    );
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn rounding_and_overrides() -> Result<()> {
        assert_eq!(raw("0.001")?, 1);
        assert_eq!(raw("-0.001")?, 0);
        let fields = Fields::from([
            ("value".into(), "1".into()),
            ("overridetable".into(), "true".into()),
            ("valueincrement".into(), "0.5".into()),
        ]);
        assert_eq!(block(&fields, 5, &[], 256)?, 3);
        Ok(())
    }
}
