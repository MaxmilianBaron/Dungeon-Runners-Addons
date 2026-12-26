use anyhow::{ensure, Context, Result};
use std::iter::Peekable;
use std::str::Chars;

#[derive(Default, Debug, Clone)]
pub struct Node {
    pub name: String,
    pub base: String,

    pub props: Vec<(String, String)>,
    pub children: Vec<Node>,
}
impl Node {
    pub fn prop(&self, key: &str) -> Option<&str> {
        self.props
            .iter()
            .rev()
            .find(|p| p.0 == key)
            .map(|p| p.1.as_str())
    }
    pub fn child(&self, key: &str) -> Option<&Self> {
        self.children
            .iter()
            .find(|c| c.name.eq_ignore_ascii_case(key))
    }
}
pub fn norm(s: &str) -> String {
    let s = s.trim();
    let s = if s.to_ascii_lowercase().ends_with(".gc") {
        &s[..s.len() - 3]
    } else {
        s
    };
    s.split(['.', '\\', '/'])
        .filter(|p| !p.is_empty())
        .collect::<Vec<_>>()
        .join(".")
}
fn strip(s: &str) -> Result<String> {
    let mut it = s.chars().peekable();
    let mut quoted = false;
    let mut prev = ' ';
    let mut out = String::with_capacity(s.len());
    while let Some(c) = it.next() {
        if c == '"' && prev != '\\' {
            quoted = !quoted;
        }
        prev = c;
        if !quoted && c == '/' {
            if it.next_if_eq(&'/').is_some() {
                while it.next_if(|v| *v != '\n').is_some() {}
                continue;
            }
            if it.next_if_eq(&'*').is_some() {
                loop {
                    let v = it.next().context("Unclosed comment")?;
                    if v == '*' && it.next_if_eq(&'/').is_some() {
                        break;
                    }
                }
                continue;
            }
        }
        out.push(c);
    }
    ensure!(!quoted, "Unclosed quote");
    Ok(out)
}
struct Reader<'a>(Peekable<Chars<'a>>);
impl Reader<'_> {
    fn ws(&mut self) {
        while self.0.next_if(|c| c.is_whitespace()).is_some() {}
    }
    fn word(&mut self) -> String {
        self.ws();
        let mut s = String::new();
        while let Some(c) = self
            .0
            .next_if(|c| c.is_alphanumeric() || "_./\\-*:".contains(*c))
        {
            s.push(c);
        }
        s
    }
    fn head(&mut self) -> Node {
        let mut name = self.word();
        let fixed = name.eq_ignore_ascii_case("static");
        if fixed {
            name = self.word();
        }
        self.ws();
        let save = self.0.clone();
        let base = if self.word().eq_ignore_ascii_case("extends") {
            self.word()
        } else {
            self.0 = save;
            String::new()
        };
        self.ws();
        Node {
            name,

            base,
            ..Node::default()
        }
    }
    fn value(&mut self) -> Result<String> {
        self.ws();
        let mut s = String::new();
        if self.0.next_if_eq(&'"').is_some() {
            loop {
                match self.0.next().context("Unclosed value")? {
                    '"' => break,
                    '\\' => s.push(self.0.next().context("Missing escape")?),
                    c => s.push(c),
                }
            }
        } else {
            while let Some(c) = self.0.next_if(|c| !";\n\r}".contains(*c)) {
                s.push(c);
            }
        }
        self.0.next_if_eq(&';');
        Ok(s.trim().to_owned())
    }
    fn block(&mut self, n: &mut Node, depth: usize) -> Result<()> {
        ensure!(depth < 128, "Definition too deep");
        loop {
            self.ws();
            ensure!(self.0.peek().is_some(), "Unclosed block");
            if self.0.next_if_eq(&'}').is_some() {
                return Ok(());
            }
            let save = self.0.clone();
            let mut h = self.head();
            if !h.name.is_empty() {
                if self.0.next_if_eq(&'=').is_some() {
                    n.props.push((h.name, self.value()?));
                    continue;
                }
                if self.0.next_if_eq(&'{').is_some() {
                    self.block(&mut h, depth + 1)?;
                    n.children.push(h);
                    continue;
                }
            }
            self.0 = save;
            while self.0.next_if(|c| !";{}\n".contains(*c)).is_some() {}
            if self.0.next_if_eq(&'{').is_some() {
                let mut d = 1;
                while d > 0 {
                    match self.0.next().context("Missing brace")? {
                        '{' => d += 1,
                        '}' => d -= 1,
                        _ => (),
                    }
                }
            } else {
                self.0.next_if(|c| *c != '}');
            }
        }
    }
}
pub fn parse(text: &str) -> Result<Node> {
    let s = strip(text)?;
    let mut r = Reader(s.chars().peekable());
    let mut root = r.head();
    ensure!(
        !root.name.is_empty() && r.0.next_if_eq(&'{').is_some(),
        "Missing root"
    );
    r.block(&mut root, 0)?;
    r.ws();
    ensure!(r.0.all(|c| c == '}' || c.is_whitespace()), "Trailing data");
    Ok(root)
}
#[test]
fn syntax() {
    let n = parse("A extends B { /*ignored*/ static C { Label=\"a//b\"; } }").unwrap();
    assert_eq!(n.base, "B");
    assert_eq!(n.children[0].name, "C");
    assert_eq!(n.children[0].prop("Label"), Some("a//b"));
    assert!(parse("Bad { /*").is_err());
    assert!(parse("Bad {Child{ }").is_err());
}

use crate::package;
use serde_json::{json, Value};
use sha2::{Digest, Sha256};
use std::{
    fs::File,
    io::{Read, Seek, SeekFrom},
    path::Path,
};
pub fn read(
    game: &Path,
    zones: bool,
    mut visit: impl FnMut(&package::Entry, Node, Value) -> Result<()>,
) -> Result<String> {
    let mut pkg = File::open(game.join("game.pkg"))?;
    let mut combined = Sha256::new();
    let special: Vec<_> = "€�‚ƒ„…†‡ˆ‰Š‹Œ�Ž��‘’“”•–—˜™š›œ�žŸ".chars().collect();
    for e in package::index(game)?
        .into_iter()
        .filter(|e| e.kind == 13 || (zones && e.kind == 16))
    {
        pkg.seek(SeekFrom::Start(e.offset as u64))?;
        let mut stored = vec![0; e.stored];
        pkg.read_exact(&mut stored)?;
        combined.update(&stored);
        let data = if e.flags & 1 != 0 {
            package::inflate(&stored, e.size)?
        } else {
            stored.clone()
        };
        ensure!(data.len() == e.size, "Invalid definition {}", e.name);
        let s: String = data
            .iter()
            .map(|&b| {
                if (128..160).contains(&b) {
                    special[(b - 128) as usize]
                } else {
                    char::from(b)
                }
            })
            .collect();
        ensure!(!s.contains('�'), "Invalid Windows-1252");
        let n = parse(&s).with_context(|| e.name.clone())?;
        let info = json!({"entry_id":e.id,"type_code":e.kind,"name":e.name,"package_offset":e.offset,"stored_size":e.stored,"decoded_size":e.size,"flags":e.flags,"storedSha256":format!("{:x}",Sha256::digest(&stored)),"decodedSha256":format!("{:x}",Sha256::digest(&data))});
        visit(&e, n, info)?;
    }
    Ok(format!("{:x}", combined.finalize()))
}
pub fn export(game: &Path, dir: &Path) -> Result<()> {
    std::fs::create_dir_all(dir)?;
    let mut merchants = crate::merchants::Merchants::default();
    let mut roots = vec![];
    let mut records = vec![];
    read(game, false, |e, n, info| {
        merchants.add(&e.name, &n)?;
        roots.push((norm(&e.name).to_lowercase(), n));
        records.push(info);
        Ok(())
    })?;
    merchants.write(dir)?;
    crate::bank::write(game, dir, &roots, records)?;
    Ok(())
}
