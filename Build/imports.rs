use anyhow::{bail, ensure, Context, Result};
use serde_json::Value;

struct Image<'a>(&'a [u8]);
impl Image<'_> {
    fn word(&self, p: usize) -> Result<usize> {
        Ok(
            u16::from_le_bytes(self.0.get(p..p + 2).context("Truncated word")?.try_into()?)
                as usize,
        )
    }
    fn dword(&self, p: usize) -> Result<usize> {
        Ok(u32::from_le_bytes(
            self.0
                .get(p..p + 4)
                .context("Truncated dword")?
                .try_into()?,
        ) as usize)
    }
    fn name(&self, p: usize) -> Result<&str> {
        let data = self.0.get(p..).context("Missing name")?;
        let n = data
            .iter()
            .take(512)
            .position(|b| *b == 0)
            .context("Unterminated name")?;
        ensure!(
            data[..n].iter().all(|c| (32..=126).contains(c)),
            "Invalid import"
        );
        Ok(std::str::from_utf8(&data[..n])?)
    }
}
pub fn validate(bytes: &[u8], contract: &[u8]) -> Result<()> {
    let doc: Value = serde_json::from_slice(contract)?;
    let image = Image(bytes);
    ensure!(image.word(0)? == 0x5a4d, "Missing DOS signature");
    let pe = image.dword(60)?;
    ensure!(
        pe < bytes.len() && image.dword(pe)? == 0x4550 && image.word(pe + 4)? == 0x14c,
        "Expected x86 PE"
    );
    let opt = pe + 24;
    ensure!(
        image.word(opt)? == 0x10b && image.word(opt + 68)? == 2,
        "Expected PE32 GUI"
    );
    for field in [40, 48] {
        ensure!(
            image.word(opt + field)? == 5 && image.word(opt + field + 2)? <= 1,
            "XP target required"
        );
    }
    ensure!(
        image.dword(opt + 200)? == 0 && image.dword(opt + 208)? == 0,
        "Delay imports or managed runtime"
    );
    let headers = image.dword(opt + 60)?;
    let count = image.word(pe + 6)?;
    ensure!((1..=96).contains(&count), "Invalid section count");
    let table = opt + image.word(pe + 20)?;
    let rva = |address: usize| -> Result<usize> {
        if address < headers && address < bytes.len() {
            return Ok(address);
        }
        for i in 0..count {
            let section = table + 40 * i;
            let start = image.dword(section + 12)?;
            if address >= start && address - start < image.dword(section + 16)? {
                let offset = image
                    .dword(section + 20)?
                    .checked_add(address - start)
                    .context("Invalid offset")?;
                ensure!(offset < bytes.len(), "Section outside image");
                return Ok(offset);
            }
        }
        bail!("Unmapped RVA")
    };
    let tls = image.dword(opt + 168)?;
    if tls != 0 {
        let p = rva(tls)?;
        ensure!(
            image.dword(p + 4)? <= image.dword(p)? && image.dword(p + 16)? == 0,
            "Static TLS is incompatible with XP"
        );
    }
    let imports = rva(image.dword(opt + 104)?)?;
    let mut total = 0;
    for i in 0..128 {
        let entry = imports + i * 20;
        let name = image.dword(entry + 12)?;
        if name == 0 {
            ensure!(total > 0, "No imports");
            println!("PASS: {total} imports across {i} modules match the XP contract.");
            return Ok(());
        }
        let module = image.name(rva(name)?)?.to_ascii_lowercase();
        let allowed = doc["imports"][&module]
            .as_array()
            .with_context(|| format!("Unknown library {module}"))?;
        let lookup = image.dword(entry)?;
        let base = rva(if lookup == 0 {
            image.dword(entry + 16)?
        } else {
            lookup
        })?;
        for j in 0..4096 {
            let thunk = image.dword(base + j * 4)?;
            if thunk == 0 {
                break;
            }
            ensure!(j < 4095, "Unterminated import table");
            let symbol = if thunk & 0x80000000 != 0 {
                format!("#{}", thunk & 65535)
            } else {
                image.name(rva(thunk)? + 2)?.to_owned()
            };
            ensure!(
                allowed.iter().any(|v| v.as_str() == Some(&symbol)),
                "Unsupported import {module}!{symbol}"
            );
            total += 1;
        }
    }
    bail!("Unterminated import directory")
}
#[test]
fn rejects_truncated_images() {
    for bytes in [&b""[..], b"MZ", &[0xff; 64]] {
        assert!(validate(bytes, b"{}").is_err())
    }
    assert!(Image(b"foo").name(0).is_err());
}

#[test]
fn validates_names_and_imports() {
    let mut file = vec![0u8; 1024];
    let mut put =
        |offset: usize, value: u32| file[offset..offset + 4].copy_from_slice(&value.to_le_bytes());
    for (offset, value) in [
        (0, 0x5a4d),
        (60, 64),
        (64, 0x4550),
        (68, 0x1014c),
        (84, 224),
        (88, 0x10b),
        (128, 5),
        (136, 5),
        (148, 1024),
        (156, 2),
        (192, 400),
        (400, 500),
        (412, 600),
        (500, 700),
    ] {
        put(offset, value);
    }
    file[600..605].copy_from_slice(b"X.dll");
    file[702..706].copy_from_slice(b"Open");
    let contract = br#"{"imports":{"x.dll":["Open"]}}"#;
    validate(&file, contract).unwrap();
    file[702] = b'Z';
    assert!(validate(&file, contract).is_err());
}
