use super::text::Text;
impl Text {
    fn hex(&self, len: usize) -> bool {
        self.len == len && hex(self.bytes())
    }
    fn definition(&self) -> bool {
        definition(self.bytes())
    }
}
fn hex(s: &[u8]) -> bool {
    s.iter().all(|b| matches!(b,b'0'..=b'9'|b'a'..=b'f'))
}
fn definition(s: &[u8]) -> bool {
    (1..=192).contains(&s.len())
        && s.iter()
            .all(|b| matches!(b,b'0'..=b'9'|b'a'..=b'z'|b'_'|b'.'|b'-'))
}
#[no_mangle]
pub unsafe extern "C" fn dr_trade_key(data: *const u8, len: usize, is_hex: bool) -> bool {
    let s = Text { data, len };
    if is_hex {
        hex(s.bytes())
    } else {
        s.definition()
    }
}
#[no_mangle]
pub extern "C" fn dr_trade_text(s: Text, limit: usize, optional: bool) -> bool {
    (optional || s.len > 0) && s.len <= limit && s.bytes().iter().all(|&b| b >= 32 && b != 127)
}
#[no_mangle]
pub extern "C" fn dr_trade_cursor(s: Text) -> bool {
    if s.len == 0 {
        return true;
    }
    let Some((prefix, suffix)) = s.bytes().split_first_chunk::<1>() else {
        return false;
    };
    if !prefix[0].is_ascii_digit() {
        return false;
    }
    let mut parts = suffix.splitn(2, |&v| v == b'.');
    parts
        .next()
        .is_some_and(|p| p.len() < 10 && p.iter().all(u8::is_ascii_digit))
        && parts.next().is_some_and(|key| key.len() == 32 && hex(key))
}
#[no_mangle]
pub extern "C" fn dr_offer(
    id: Text,
    revision: u32,
    wanted: Text,
    signature: Text,
    has_label: bool,
) -> bool {
    id.hex(32)
        && revision != 0
        && (wanted.len == 0 || (wanted.definition() && has_label))
        && (signature.len == 0 || (wanted.len != 0 && signature.hex(64)))
}
#[no_mangle]
pub extern "C" fn dr_trade_item(item: Text, signature: Text, lines: usize) -> bool {
    item.definition() && signature.hex(64) && (1..=28).contains(&lines)
}
