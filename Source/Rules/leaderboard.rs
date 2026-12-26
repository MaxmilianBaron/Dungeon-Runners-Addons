//! Validate one official standings feed and format the display values.
//! Strings refer to the caller's decoded JSON arena for the duration of a read.
use super::json::{Dom, JsonDocument, JsonNode, JsonType, TextSpan, JSON_NO_NODE};

const LEVEL: u32 = 0;
const GOLD: u32 = 1;
const PLAYED: u32 = 2;
const PVP: u32 = 3;
const WEEK: u32 = 4;
const MAX_ROWS: usize = 100;
const LAST_TIMESTAMP: u64 = 4_102_444_800;
const MISSING: u64 = u64::MAX;
const UNSUPPORTED: i32 = 1;
const INVALID_NUMBER: i32 = 2;
const INVALID_TEXT: i32 = 3;
const DUPLICATE: i32 = 4;
const MISSING_VALUE: i32 = 5;

#[repr(C)]
#[derive(Default, Copy, Clone)]
pub struct BoardRow {
    gold: u64,
    played: u64,
    reached: u64,
    name: TextSpan,
    class: TextSpan,
    rating: TextSpan,
    level: u32,
    rank: u32,
}
#[repr(C)]
#[derive(Default)]
pub struct BoardHeader {
    generated: u64,
    count: u32,
    stale: u32,
}

#[no_mangle]
pub extern "C" fn dr_board_feed(category: u32, week: bool) -> u32 {
    match category {
        LEVEL | GOLD | PLAYED => category,
        _ if week => WEEK,
        _ => PVP,
    }
}

fn number(dom: &Dom, index: u32, key: &[u8], limit: u64) -> Result<Option<u64>, i32> {
    let Some(child) = dom.find_child(index, key) else {
        return Ok(None);
    };
    if dom.node(child).ok_or(UNSUPPORTED)?.kind == JsonType::Null {
        return Ok(None);
    }
    dom.integer(child, limit)
        .map(Some)
        .map_err(|_| INVALID_NUMBER)
}

fn name(dom: &Dom, index: u32, key: &[u8], max: usize, optional: bool) -> Result<TextSpan, i32> {
    let Some(child) = dom.find_child(index, key) else {
        return if optional {
            Ok(TextSpan::default())
        } else {
            Err(INVALID_TEXT)
        };
    };
    let span = dom
        .string_ref(child, max, false)
        .map_err(|_| INVALID_TEXT)?;
    if !dom
        .slice(span)
        .ok_or(INVALID_TEXT)?
        .iter()
        .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'_' | b' '))
    {
        return Err(INVALID_TEXT);
    }
    Ok(span)
}

fn read(dom: &Dom, root: u32, feed: u32, output: &mut [BoardRow]) -> Result<BoardHeader, i32> {
    let generated = number(dom, root, b"generated_at", LAST_TIMESTAMP)?
        .filter(|v| *v > 0)
        .ok_or(UNSUPPORTED)?;
    let stale = dom
        .bool_value(dom.find_child(root, b"stale").ok_or(UNSUPPORTED)?)
        .map_err(|_| UNSUPPORTED)?;
    let array = dom
        .require_child(root, b"rows", JsonType::Array)
        .map_err(|_| UNSUPPORTED)?;
    let rows = dom.node(array).ok_or(UNSUPPORTED)?;
    let count = rows.child_count as usize;
    if count > MAX_ROWS || count > output.len() || feed > WEEK {
        return Err(UNSUPPORTED);
    }
    let mut index = rows.first_child;
    for i in 0..count {
        let player = name(dom, index, b"name", 64, false)?;
        let class = name(dom, index, b"class", 24, true)?;
        let key = dom.slice(player).ok_or(INVALID_TEXT)?;
        if output.iter().take(i).any(|row| {
            dom.slice(row.name)
                .is_some_and(|s| s.eq_ignore_ascii_case(key))
        }) {
            return Err(DUPLICATE);
        }
        let level = number(dom, index, b"level", 100)?.unwrap_or(0) as u32;
        let gold = number(dom, index, b"gold", i64::MAX as u64)?.unwrap_or(MISSING);
        let played = number(dom, index, b"played_seconds", i64::MAX as u64)?.unwrap_or(MISSING);
        let reached = number(dom, index, b"leveled_at", LAST_TIMESTAMP)?.unwrap_or(MISSING);
        // Keep the native platform's decimal conversion and rounding for ratings.
        let rating = match dom.find_child(index, b"rating").and_then(|n| dom.node(n)) {
            None => TextSpan::default(),
            Some(node) if node.kind == JsonType::Null => TextSpan::default(),
            Some(node) if node.kind == JsonType::Number => {
                dom.text_ref(node).ok_or(INVALID_NUMBER)?
            }
            _ => return Err(INVALID_NUMBER),
        };
        let mut rank = i as u32 + 1;
        if feed == PVP || feed == WEEK {
            rank = number(dom, index, b"rank", 100)?.unwrap_or(rank as u64) as u32;
            if rank == 0 || rating.len == 0 {
                return Err(MISSING_VALUE);
            }
        }
        if (feed == LEVEL && level == 0)
            || (feed == GOLD && gold == MISSING)
            || (feed == PLAYED && played == MISSING)
        {
            return Err(MISSING_VALUE);
        }
        *output.get_mut(i).ok_or(UNSUPPORTED)? = BoardRow {
            gold,
            played,
            reached,
            name: player,
            class,
            rating,
            level,
            rank,
        };
        index = dom.node(index).ok_or(UNSUPPORTED)?.next_sibling;
    }
    if index != JSON_NO_NODE {
        return Err(UNSUPPORTED);
    }
    Ok(BoardHeader {
        generated,
        count: rows.child_count,
        stale: stale as u32,
    })
}

/// # Safety
/// The document and arenas must come from the same successful dr_json_parse.
/// The caller provides 100 writable rows and a disjoint header.
#[no_mangle]
pub unsafe extern "C" fn dr_board_read(
    doc: &JsonDocument,
    nodes: *const JsonNode,
    text: *const u8,
    feed: u32,
    rows: &mut [BoardRow; MAX_ROWS],
    header: &mut BoardHeader,
) -> i32 {
    *header = BoardHeader::default();
    if nodes.is_null() || text.is_null() {
        return UNSUPPORTED;
    }
    let dom = Dom {
        nodes: unsafe { core::slice::from_raw_parts(nodes, doc.node_count as usize) },
        text: unsafe { core::slice::from_raw_parts(text, doc.text_len as usize) },
    };
    match read(&dom, doc.root, feed, rows) {
        Ok(result) => {
            *header = result;
            0
        }
        Err(status) => status,
    }
}

struct Label<'a> {
    out: &'a mut [u8],
    len: usize,
}
impl Label<'_> {
    fn put(&mut self, c: u8) -> Option<()> {
        *self.out.get_mut(self.len)? = c;
        self.len += 1;
        Some(())
    }
    fn number(&mut self, mut value: u64) -> Option<()> {
        let mut digits = [0u8; 20];
        let mut count = 0;
        loop {
            *digits.get_mut(count)? = b'0' + (value % 10) as u8;
            count += 1;
            value /= 10;
            if value == 0 {
                break;
            }
        }
        for i in (0..count).rev() {
            self.put(*digits.get(i)?)?;
            if i > 0 && i % 3 == 0 {
                self.put(b',')?;
            }
        }
        Some(())
    }
    fn format(&mut self, value: u64, duration: bool) -> Option<usize> {
        if duration {
            self.number(value / 86400)?;
            self.put(b'd')?;
            self.put(b' ')?;
            self.number(value / 3600 % 24)?;
            self.put(b'h')?;
            self.put(b' ')?;
            self.number(value / 60 % 60)?;
            self.put(b'm')?;
        } else {
            self.number(value)?;
        }
        Some(self.len)
    }
}
#[no_mangle]
pub extern "C" fn dr_board_format(value: u64, duration: bool, output: &mut [u8; 40]) -> usize {
    Label {
        out: output,
        len: 0,
    }
    .format(value, duration)
    .unwrap_or(0)
}

#[cfg(test)]
mod tests {
    use super::super::json;
    use super::*;
    fn parse(rows: &str, feed: u32) -> Result<Vec<BoardRow>, i32> {
        let input = format!(r#"{{"rows":[{rows}],"generated_at":123,"stale":true}}"#);
        let mut nodes = vec![JsonNode::empty(); json::JSON_NODE_LIMIT];
        let mut text = vec![0; input.len()];
        let doc = json::parse_json(input.as_bytes(), &mut nodes, &mut text).unwrap();
        let mut rows = [BoardRow::default(); MAX_ROWS];
        let mut header = BoardHeader::default();
        let status = unsafe {
            dr_board_read(
                &doc,
                nodes.as_ptr(),
                text.as_ptr(),
                feed,
                &mut rows,
                &mut header,
            )
        };
        if status != 0 {
            return Err(status);
        }
        assert_eq!((header.generated, header.stale), (123, 1));
        Ok(rows[..header.count as usize].to_vec())
    }
    #[test]
    fn standings_distinguish_zero_missing_and_duplicates() {
        let row = r#"{"name":"Hero","gold":0,"played_seconds":null,"level":100}"#;
        assert_eq!(parse(row, GOLD).unwrap()[0].gold, 0);
        assert!(matches!(parse(row, PLAYED), Err(MISSING_VALUE)));
        assert!(matches!(
            parse(&format!("{row},{}", row.replace("Hero", "hero")), LEVEL),
            Err(DUPLICATE)
        ));
        assert!(matches!(
            parse(r#"{"name":"x","level":101}"#, LEVEL),
            Err(INVALID_NUMBER)
        ));
        assert!(matches!(
            parse(r#"{"name":"x","rating":1,"rank":0}"#, PVP),
            Err(MISSING_VALUE)
        ));
        assert_eq!(
            parse(r#"{"name":"x","rating":0,"rank":21}"#, WEEK).unwrap()[0].rank,
            21
        );
        assert_eq!(dr_board_feed(3, true), WEEK);
        assert_eq!(dr_board_feed(3, false), PVP);
        assert_eq!(dr_board_feed(1, true), GOLD);
    }
    #[test]
    fn display_handles_large_totals() {
        for (n, duration, expected) in [
            (0, false, "0"),
            (u64::MAX, false, "18,446,744,073,709,551,615"),
            (90061, true, "1d 1h 1m"),
            (86400000, true, "1,000d 0h 0m"),
        ] {
            let mut out = [0; 40];
            let length = dr_board_format(n, duration, &mut out);
            assert_eq!(&out[..length], expected.as_bytes());
        }
    }
}
