use super::text::Text;
pub(super) fn hex(s: &[u8]) -> bool {
    s.iter().all(|b| matches!(b,b'0'..=b'9'|b'a'..=b'f'))
}
pub(super) fn definition(s: &[u8]) -> bool {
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
        definition(s.bytes())
    }
}
#[no_mangle]
pub extern "C" fn dr_trade_text(s: Text, limit: usize, optional: bool) -> bool {
    super::json::valid_text(s.bytes(), limit, optional)
}
#[no_mangle]
pub extern "C" fn dr_trade_cursor(s: Text) -> bool {
    valid_cursor(s.bytes())
}
pub(super) fn valid_cursor(s: &[u8]) -> bool {
    if s.is_empty() {
        return true;
    }
    let Some((prefix, suffix)) = s.split_first_chunk::<1>() else {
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
    valid_offer(
        id.bytes(),
        revision,
        wanted.bytes(),
        signature.bytes(),
        has_label,
    )
}
pub(super) fn valid_offer(
    id: &[u8],
    revision: u32,
    wanted: &[u8],
    signature: &[u8],
    has_label: bool,
) -> bool {
    id.len() == 32
        && hex(id)
        && revision != 0
        && (wanted.is_empty() || (definition(wanted) && has_label))
        && (signature.is_empty() || (!wanted.is_empty() && signature.len() == 64 && hex(signature)))
}
#[no_mangle]
pub extern "C" fn dr_trade_item(item: Text, signature: Text, lines: usize) -> bool {
    valid_item(item.bytes(), signature.bytes(), lines)
}
pub(super) fn valid_item(item: &[u8], signature: &[u8], lines: usize) -> bool {
    definition(item) && signature.len() == 64 && hex(signature) && (1..=28).contains(&lines)
}
