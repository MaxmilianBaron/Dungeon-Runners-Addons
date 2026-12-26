use anyhow::{ensure, Context, Result};
use serde_json::Value;
pub fn generate(bytes: &[u8]) -> Result<String> {
    let doc: Value = serde_json::from_slice(bytes)?;
    let min = doc["minimumSize"].as_u64().context("minimumSize")?;
    let max = doc["maximumSize"].as_u64().context("maximumSize")?;
    ensure!(
        doc["schema"] == 1 && 64 <= min && min <= max && max <= 33554432,
        "Invalid compatibility profile"
    );
    let ranges = doc["ranges"].as_array().context("ranges")?;
    ensure!((1..=512).contains(&ranges.len()), "Invalid range count");
    let mut rows = Vec::new();
    let mut end = 0;
    for item in ranges {
        let offset = item["offset"].as_u64().context("offset")?;
        let len = item["length"].as_u64().context("length")?;
        ensure!(
            offset >= end && offset < min && (1..=262144).contains(&len) && len <= min - offset,
            "Overlapping or invalid range"
        );
        let hashes = item["sha256"].as_array().context("sha256")?;
        ensure!((1..=4).contains(&hashes.len()), "Invalid hash count");
        let mut quoted = Vec::new();
        for h in hashes {
            let hash = h.as_str().context("digest")?;
            ensure!(
                hash.len() == 64
                    && hash
                        .bytes()
                        .all(|b| b.is_ascii_hexdigit() && !b.is_ascii_uppercase()),
                "Invalid digest"
            );
            quoted.push(format!("\"{hash}\""));
        }
        rows.push(format!("    {{{offset},{len},{{{}}}}}", quoted.join(",")));
        end = offset + len;
    }
    Ok(format!("#pragma once\n\nstruct ClientProtectedRange {{ unsigned offset,length; const char* hashes[4]; }};\ninline constexpr unsigned ClientMinimumSize = {min};\ninline constexpr unsigned ClientMaximumSize = {max};\ninline constexpr ClientProtectedRange ClientProtectedRanges[] = {{\n{}\n}};\n",rows.join(",\n")))
}
#[test]
fn profile_boundaries() {
    let raw = include_bytes!("../Source/client_compatibility.json");
    assert!(generate(raw).is_ok());
    let mut doc: Value = serde_json::from_slice(raw).unwrap();
    let first = doc["ranges"][0].clone();
    doc["ranges"] = serde_json::json!([first, first]);
    assert!(generate(doc.to_string().as_bytes()).is_err());
    doc["ranges"] = serde_json::json!([first]);
    for bad in [
        serde_json::json!(u64::MAX),
        serde_json::json!(-1),
        serde_json::json!(true),
    ] {
        doc["ranges"][0]["offset"] = bad;
        assert!(generate(doc.to_string().as_bytes()).is_err());
    }
}
