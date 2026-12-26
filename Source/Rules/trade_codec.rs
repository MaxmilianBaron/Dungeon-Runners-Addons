//! Pure, allocation-free Trade Auction offer/page codecs.
//!
//! Sibling module of `json` in the rules crate: uses the existing
//! `super::json` allocation-free DOM (no duplicated module, no duplicated
//! `dr_json_parse` symbol). Provides `no_std`-compatible equivalents of
//! `TradeAuction::ReadPage` and `TradeAuction::Write` from
//! `Source/trade_auction.h`, mirroring the validation helpers from
//! `Source/Rules/trade.rs`.
//!
//! All buffers are borrowed for one synchronous call. No ownership crosses
//! the ABI. Parsed pages reference the caller-provided JSON text arena;
//! serialized JSON is written into a caller-provided output buffer.
//! Non-test code performs only checked accesses and contains no panicking
//! or bounds-checked paths.

use super::json::{self, Dom, JsonNode, JsonType, TextSpan as DrTextRef, JSON_NO_NODE};

// ---------------------------------------------------------------------------
// Status codes (must match Source/trade_rules.h)
// ---------------------------------------------------------------------------

pub const DR_TRADE_OK: i32 = 0;
pub const DR_TRADE_INVALID_CURSOR: i32 = -6;
pub const DR_TRADE_SELECT_ITEM: i32 = -7;
pub const DR_TRADE_INVALID: i32 = -1;
pub const DR_TRADE_NODE_CAPACITY: i32 = -2;
pub const DR_TRADE_TEXT_CAPACITY: i32 = -3;
pub const DR_TRADE_BAD_ARGUMENT: i32 = -4;
pub const DR_TRADE_OUTPUT_TOO_SMALL: i32 = -5;

// ---------------------------------------------------------------------------
// Limits (must match Source/trade_rules.h and Source/trade_auction.h)
// ---------------------------------------------------------------------------

pub const MAX_OFFERS: usize = 6;
pub const MAX_WANTED_OPTIONS: usize = 8;
pub const MAX_STATS: usize = 28;

const LIMIT_ID: usize = 32;
const LIMIT_CHARACTER: usize = 64;
const LIMIT_WANTED: usize = 160;
const LIMIT_WANTED_DEFINITION: usize = 192;
const LIMIT_WANTED_SIGNATURE: usize = 64;
const LIMIT_OPTION: usize = 192;
const LIMIT_ITEM_DEFINITION: usize = 192;
const LIMIT_ITEM_NAME: usize = 160;
const LIMIT_ITEM_SIGNATURE: usize = 64;
const LIMIT_STAT: usize = 192;
const LIMIT_NEXT: usize = 43;
const LIMIT_PAGE_COUNT: u64 = 2147483646;
const LIMIT_REVISION: u64 = 2147483646;
const LIMIT_ROLL_TIER: u64 = 3;

// ---------------------------------------------------------------------------
// FFI types (must match Source/trade_rules.h)
// ---------------------------------------------------------------------------

/// A pointer+length view of a byte string. Used for Write inputs.
#[repr(C)]
pub struct DrText {
    pub data: *const u8,
    pub len: usize,
}

impl DrText {
    /// # Safety
    /// `data` must be valid for `len` bytes for the duration of the call.
    unsafe fn bytes(&self) -> &[u8] {
        if self.len == 0 {
            return &[];
        }
        unsafe { core::slice::from_raw_parts(self.data, self.len) }
    }
}

#[repr(C)]
pub struct DrItemOut {
    pub definition: DrTextRef,
    pub name: DrTextRef,
    pub signature: DrTextRef,
    pub stats: [DrTextRef; MAX_STATS],
    pub stats_count: u32,
    pub roll_tier: u32,
    pub item_kind: u32,
}

#[repr(C)]
pub struct DrOfferOut {
    pub id: DrTextRef,
    pub character: DrTextRef,
    pub wanted: DrTextRef,
    pub wanted_definition: DrTextRef,
    pub wanted_signature: DrTextRef,
    pub wanted_options: [DrTextRef; MAX_WANTED_OPTIONS],
    pub wanted_options_count: u32,
    pub revision: u32,
    pub closed: u32,
    pub item: DrItemOut,
}

#[repr(C)]
pub struct DrPageOut {
    pub offers: [DrOfferOut; MAX_OFFERS],
    pub offers_count: u32,
    pub next: DrTextRef,
    pub page_count: u32,
    pub has_page_count: u32,
}

#[repr(C)]
pub struct DrItemIn {
    pub definition: DrText,
    pub name: DrText,
    pub signature: DrText,
    pub stats: *const DrText,
    pub stats_count: usize,
    pub roll_tier: u32,
}

#[repr(C)]
pub struct DrOfferIn {
    pub id: DrText,
    pub character: DrText,
    pub wanted: DrText,
    pub item: DrItemIn,
    pub revision: u32,
    pub closed: u32,
    pub wanted_definition: DrText,
    pub wanted_signature: DrText,
    pub wanted_options: *const DrText,
    pub wanted_options_count: usize,
}

// Compile-time layout assertions, target-correct for both i686 and x86_64:
// DrTextRef is two u32 (8 bytes on every target); DrText is a pointer plus
// a usize, i.e. exactly 2 * size_of::<usize>() bytes (8 on i686, 16 on
// x86_64).
const _: () = {
    assert!(core::mem::size_of::<DrTextRef>() == 8);
    assert!(core::mem::size_of::<DrText>() == 2 * core::mem::size_of::<usize>());
};

// ---------------------------------------------------------------------------
use super::trade::{definition as is_definition, valid_cursor, valid_item, valid_offer};

// ---------------------------------------------------------------------------
// ReadPage (mirror of TradeAuction::ReadPage)
// ---------------------------------------------------------------------------

fn read_page(dom: &Dom, root: u32, page: &mut DrPageOut) -> Result<(), ()> {
    let root_node = dom.node(root).ok_or(())?;
    if root_node.kind != JsonType::Object {
        return Err(());
    }

    // Optional pageCount.
    page.has_page_count = 0;
    page.page_count = 0;
    if let Some(count_index) = dom.find_child(root, b"pageCount") {
        let value = dom.integer(count_index, LIMIT_PAGE_COUNT)?;
        page.page_count = value as u32;
        page.has_page_count = 1;
    }

    // Required offers array.
    let offers_index = dom.require_child(root, b"offers", JsonType::Array)?;
    let offers_node = dom.node(offers_index).ok_or(())?;
    let count = offers_node.child_count as usize;
    if count > MAX_OFFERS {
        return Err(());
    }
    page.offers_count = count as u32;

    let mut current = offers_node.first_child;
    let mut offer_index = 0usize;
    while current != JSON_NO_NODE && offer_index < count {
        let row = dom.node(current).ok_or(())?;
        if row.kind != JsonType::Object {
            return Err(());
        }

        // Parse every field into locals first, then commit to the output
        // slot. This keeps all accesses checked and avoids overlapping
        // borrows of the page.

        // id
        let id_index = dom.require_child(current, b"id", JsonType::String)?;
        let id_ref = dom.string_ref(id_index, LIMIT_ID, false)?;
        let id = dom.slice(id_ref).ok_or(())?;

        // character
        let char_index = dom.require_child(current, b"character", JsonType::String)?;
        let character_ref = dom.string_ref(char_index, LIMIT_CHARACTER, false)?;

        // wanted
        let wanted_index = dom.require_child(current, b"wanted", JsonType::String)?;
        let wanted_ref = dom.string_ref(wanted_index, LIMIT_WANTED, true)?;
        let wanted = dom.slice(wanted_ref).ok_or(())?;

        // wantedDefinition
        let wd_index = dom.require_child(current, b"wantedDefinition", JsonType::String)?;
        let wd_ref = dom.string_ref(wd_index, LIMIT_WANTED_DEFINITION, true)?;
        let wanted_def = dom.slice(wd_ref).ok_or(())?;

        // wantedSignature
        let ws_index = dom.require_child(current, b"wantedSignature", JsonType::String)?;
        let ws_ref = dom.string_ref(ws_index, LIMIT_WANTED_SIGNATURE, true)?;
        let wanted_sig = dom.slice(ws_ref).ok_or(())?;

        // revision
        let rev_index = dom.require_child(current, b"revision", JsonType::Number)?;
        let revision = dom.integer(rev_index, LIMIT_REVISION)? as u32;

        // closed
        let closed_index = dom.require_child(current, b"closed", JsonType::Bool)?;
        let closed = dom.bool_value(closed_index)? as u32;

        // wantedOptions (optional, max 8 raw entries, "Tier: " labels filtered)
        let mut options_buf = [DrTextRef::default(); MAX_WANTED_OPTIONS];
        let mut options_count = 0usize;
        if let Some(options_index) = dom.find_child(current, b"wantedOptions") {
            let options_node = dom.node(options_index).ok_or(())?;
            if options_node.kind != JsonType::Array
                || options_node.child_count as usize > MAX_WANTED_OPTIONS
            {
                return Err(());
            }
            let mut opt_current = options_node.first_child;
            while opt_current != JSON_NO_NODE {
                let opt_node = dom.node(opt_current).ok_or(())?;
                if opt_node.kind != JsonType::String {
                    return Err(());
                }
                let label_ref = dom.string_ref(opt_current, LIMIT_OPTION, false)?;
                let label = dom.slice(label_ref).ok_or(())?;
                if !label.starts_with(b"Tier: ") {
                    let Some(slot) = options_buf.get_mut(options_count) else {
                        return Err(());
                    };
                    *slot = label_ref;
                    options_count += 1;
                }
                opt_current = opt_node.next_sibling;
            }
        }

        // item must exist and be Object or Null.
        let item_index = dom.find_child(current, b"item").ok_or(())?;
        let item_node = dom.node(item_index).ok_or(())?;
        if item_node.kind != JsonType::Object && item_node.kind != JsonType::Null {
            return Err(());
        }

        // dr_offer validation (see valid_offer for the parameter binding).
        let has_label = !wanted.is_empty();
        if !valid_offer(id, revision, wanted_def, wanted_sig, has_label) {
            return Err(());
        }

        // Duplicate id check against previously parsed offers.
        for i in 0..offer_index {
            let Some(prev) = page.offers.get(i) else {
                return Err(());
            };
            if dom.refs_equal(prev.id, id_ref) {
                return Err(());
            }
        }

        // Parse item if it is an object.
        let mut item_kind = 0u32;
        let mut item_def_ref = DrTextRef::default();
        let mut item_name_ref = DrTextRef::default();
        let mut item_sig_ref = DrTextRef::default();
        let mut roll_tier = 0u32;
        let mut stats_buf = [DrTextRef::default(); MAX_STATS];
        let mut stats_count = 0usize;
        if item_node.kind == JsonType::Object {
            item_kind = 1;

            let def_index = dom.require_child(item_index, b"definition", JsonType::String)?;
            let def_ref = dom.string_ref(def_index, LIMIT_ITEM_DEFINITION, false)?;
            item_def_ref = def_ref;
            let item_def = dom.slice(def_ref).ok_or(())?;

            let name_index = dom.require_child(item_index, b"name", JsonType::String)?;
            item_name_ref = dom.string_ref(name_index, LIMIT_ITEM_NAME, false)?;

            let sig_index = dom.require_child(item_index, b"signature", JsonType::String)?;
            let sig_ref = dom.string_ref(sig_index, LIMIT_ITEM_SIGNATURE, false)?;
            item_sig_ref = sig_ref;
            let item_sig = dom.slice(sig_ref).ok_or(())?;

            if let Some(tier_index) = dom.find_child(item_index, b"rollTier") {
                roll_tier = dom.integer(tier_index, LIMIT_ROLL_TIER)? as u32;
            }

            let stats_index = dom.require_child(item_index, b"stats", JsonType::Array)?;
            let stats_node = dom.node(stats_index).ok_or(())?;
            let stats_len = stats_node.child_count as usize;
            if !valid_item(item_def, item_sig, stats_len) {
                return Err(());
            }
            let mut stat_current = stats_node.first_child;
            let mut si = 0usize;
            while stat_current != JSON_NO_NODE && si < stats_len {
                let stat_ref = dom.string_ref(stat_current, LIMIT_STAT, false)?;
                let Some(slot) = stats_buf.get_mut(si) else {
                    return Err(());
                };
                *slot = stat_ref;
                si += 1;
                stat_current = dom.node(stat_current).ok_or(())?.next_sibling;
            }
            if si != stats_len {
                return Err(());
            }
            stats_count = stats_len;
        }

        // Commit the parsed offer to the output slot.
        let Some(offer) = page.offers.get_mut(offer_index) else {
            return Err(());
        };
        offer.id = id_ref;
        offer.character = character_ref;
        offer.wanted = wanted_ref;
        offer.wanted_definition = wd_ref;
        offer.wanted_signature = ws_ref;
        offer.revision = revision;
        offer.closed = closed;
        offer.wanted_options = options_buf;
        offer.wanted_options_count = options_count as u32;
        offer.item.item_kind = item_kind;
        offer.item.definition = item_def_ref;
        offer.item.name = item_name_ref;
        offer.item.signature = item_sig_ref;
        offer.item.roll_tier = roll_tier;
        offer.item.stats = stats_buf;
        offer.item.stats_count = stats_count as u32;

        offer_index += 1;
        current = row.next_sibling;
    }

    if offer_index != count {
        return Err(());
    }

    // next (required, validated as a page cursor).
    let next_index = dom.require_child(root, b"next", JsonType::String)?;
    page.next = dom.string_ref(next_index, LIMIT_NEXT, true)?;

    Ok(())
}

// ---------------------------------------------------------------------------
// Write (mirror of TradeAuction::Write)
// ---------------------------------------------------------------------------

/// Output sink abstraction so the same serialization logic can run in
/// counting mode (to determine the required buffer size) and writing mode.
/// All implementations are panic-free.
trait Out {
    fn push(&mut self, bytes: &[u8]) -> Result<(), ()>;
    fn push_u32(&mut self, value: u32) -> Result<(), ()>;
}

struct Counter(usize);

impl Out for Counter {
    fn push(&mut self, bytes: &[u8]) -> Result<(), ()> {
        self.0 = self.0.checked_add(bytes.len()).ok_or(())?;
        Ok(())
    }
    fn push_u32(&mut self, value: u32) -> Result<(), ()> {
        let mut n = 0usize;
        let mut v = value;
        loop {
            n += 1;
            v /= 10;
            if v == 0 {
                break;
            }
        }
        self.0 = self.0.checked_add(n).ok_or(())?;
        Ok(())
    }
}

struct BufWriter<'a> {
    buf: &'a mut [u8],
    pos: usize,
}

impl<'a> BufWriter<'a> {
    fn new(buf: &'a mut [u8]) -> Self {
        Self { buf, pos: 0 }
    }
}

impl<'a> Out for BufWriter<'a> {
    fn push(&mut self, bytes: &[u8]) -> Result<(), ()> {
        let end = self.pos.checked_add(bytes.len()).ok_or(())?;
        let Some(destination) = self.buf.get_mut(self.pos..end) else {
            return Err(());
        };
        if destination.len() != bytes.len() {
            return Err(());
        }
        // Manual copy: no copy_from_slice (which carries a panic branch).
        for (d, s) in destination.iter_mut().zip(bytes.iter()) {
            *d = *s;
        }
        self.pos = end;
        Ok(())
    }
    fn push_u32(&mut self, value: u32) -> Result<(), ()> {
        let mut digits = [0u8; 10];
        let mut len = 0usize;
        let mut v = value;
        loop {
            let Some(slot) = digits.get_mut(len) else {
                return Err(());
            };
            *slot = b'0' + (v % 10) as u8;
            len += 1;
            v /= 10;
            if v == 0 {
                break;
            }
        }
        for i in 0..len {
            let Some(&b) = digits.get(len - 1 - i) else {
                return Err(());
            };
            self.push(&[b])?;
        }
        Ok(())
    }
}

fn quote<W: Out>(w: &mut W, text: &[u8]) -> Result<(), ()> {
    w.push(b"\"")?;
    for &b in text {
        if b < 32 || b == 127 {
            return Err(());
        }
        if b == b'"' || b == b'\\' {
            w.push(b"\\")?;
        }
        w.push(&[b])?;
    }
    w.push(b"\"")?;
    Ok(())
}

/// # Safety
/// `lines` must be valid for `count` DrText values, and each DrText must be
/// valid for its len.
unsafe fn write_lines<W: Out>(w: &mut W, lines: *const DrText, count: usize) -> Result<(), ()> {
    w.push(b"[")?;
    for i in 0..count {
        if i > 0 {
            w.push(b",")?;
        }
        let line = unsafe { &*lines.add(i) };
        let text = unsafe { line.bytes() };
        quote(w, text)?;
    }
    w.push(b"]")?;
    Ok(())
}

/// # Safety
/// All DrText fields in `offer` and the arrays they point to must be valid.
unsafe fn write_offer<W: Out>(w: &mut W, offer: &DrOfferIn) -> Result<(), ()> {
    let wanted_def = unsafe { offer.wanted_definition.bytes() };
    let wanted_sig = unsafe { offer.wanted_signature.bytes() };
    let wanted = unsafe { offer.wanted.bytes() };
    let item_def = unsafe { offer.item.definition.bytes() };
    let wanted_only = item_def.is_empty();
    let has_wanted_options = offer.wanted_options_count > 0;

    w.push(b"{\"revision\":")?;
    w.push_u32(offer.revision)?;

    if offer.closed != 0 {
        w.push(b",\"closed\":true}")?;
        return Ok(());
    }

    if wanted_def.is_empty()
        && !wanted_only
        && wanted.is_empty()
        && wanted_sig.is_empty()
        && !has_wanted_options
    {
        w.push(b",\"wanted\":\"\",\"match\":null")?;
    } else {
        if !is_definition(wanted_def) || wanted.is_empty() {
            return Err(());
        }
        w.push(b",\"wanted\":")?;
        quote(w, wanted)?;
        w.push(b",\"match\":{\"definition\":")?;
        quote(w, wanted_def)?;
        w.push(b",\"signature\":")?;
        quote(w, wanted_sig)?;
        w.push(b",\"options\":")?;
        unsafe { write_lines(w, offer.wanted_options, offer.wanted_options_count) }?;
        w.push(b"}")?;
    }

    if offer.revision == 0 {
        w.push(b",\"character\":")?;
        let character = unsafe { offer.character.bytes() };
        quote(w, character)?;
        if wanted_only {
            w.push(b",\"item\":null}")?;
            return Ok(());
        }
        w.push(b",\"item\":{\"definition\":")?;
        quote(w, item_def)?;
        w.push(b",\"name\":")?;
        let item_name = unsafe { offer.item.name.bytes() };
        quote(w, item_name)?;
        w.push(b",\"signature\":")?;
        let item_sig = unsafe { offer.item.signature.bytes() };
        quote(w, item_sig)?;
        w.push(b",\"stats\":")?;
        unsafe { write_lines(w, offer.item.stats, offer.item.stats_count) }?;
        if offer.item.roll_tier >= 1 && offer.item.roll_tier <= 3 {
            w.push(b",\"rollTier\":")?;
            w.push_u32(offer.item.roll_tier)?;
        }
        w.push(b"}")?;
    }

    w.push(b"}")?;
    Ok(())
}

// ---------------------------------------------------------------------------
// FFI entry points (C ABI unchanged)
// ---------------------------------------------------------------------------

unsafe fn mut_slice<'a, T>(ptr: *mut T, len: usize) -> &'a mut [T] {
    if len == 0 {
        &mut []
    } else {
        unsafe { core::slice::from_raw_parts_mut(ptr, len) }
    }
}

/// Parse one Trade Auction JSON page into caller-owned storage.
///
/// # Safety
/// `source` must be valid for `source_len` bytes. Nonzero-capacity `nodes`
/// and `text` pointers must be valid for their respective capacities, and
/// `page` must be valid for writes. The input, node array, text arena, and
/// page must not overlap. No pointer is retained after this call returns.
#[no_mangle]
pub unsafe extern "C" fn dr_trade_read_page(
    source: *const u8,
    source_len: usize,
    nodes: *mut JsonNode,
    node_capacity: usize,
    text: *mut u8,
    text_capacity: usize,
    page: *mut DrPageOut,
) -> i32 {
    if page.is_null() {
        return DR_TRADE_BAD_ARGUMENT;
    }
    unsafe { *page = core::mem::zeroed() };
    if (source_len != 0 && source.is_null())
        || (node_capacity != 0 && nodes.is_null())
        || (text_capacity != 0 && text.is_null())
    {
        return DR_TRADE_BAD_ARGUMENT;
    }
    if source_len == 0 || source_len > json::JSON_BODY_LIMIT {
        return DR_TRADE_INVALID;
    }
    let source_slice = unsafe { core::slice::from_raw_parts(source, source_len) };
    let nodes_slice = unsafe { mut_slice(nodes, node_capacity) };
    let text_slice = unsafe { mut_slice(text, text_capacity) };
    let document = match json::parse_json(source_slice, nodes_slice, text_slice) {
        Ok(doc) => doc,
        Err(json::JsonError::Invalid) => return DR_TRADE_INVALID,
        Err(json::JsonError::NodeCapacity) => return DR_TRADE_NODE_CAPACITY,
        Err(json::JsonError::TextCapacity) => return DR_TRADE_TEXT_CAPACITY,
    };
    let dom = Dom {
        nodes: nodes_slice,
        text: text_slice,
    };
    let page = unsafe { &mut *page };
    match read_page(&dom, document.root, page) {
        Ok(()) if dom.slice(page.next).is_some_and(valid_cursor) => DR_TRADE_OK,
        Ok(()) => DR_TRADE_INVALID_CURSOR,
        Err(()) => DR_TRADE_INVALID,
    }
}

/// Serialize one Trade Auction offer to JSON.
///
/// # Safety
/// `offer` must be valid for reads. All DrText fields within it and the
/// arrays they reference must be valid for their lengths. `output` must be
/// valid for `output_capacity` bytes when non-null and capacity is nonzero.
/// `required` must be valid for writes.
#[no_mangle]
pub unsafe extern "C" fn dr_trade_write_offer(
    offer: *const DrOfferIn,
    output: *mut u8,
    output_capacity: usize,
    required: *mut usize,
) -> i32 {
    if offer.is_null() || required.is_null() {
        return DR_TRADE_BAD_ARGUMENT;
    }
    if output_capacity != 0 && output.is_null() {
        return DR_TRADE_BAD_ARGUMENT;
    }
    unsafe { *required = 0 };
    let offer_ref = unsafe { &*offer };
    if (offer_ref.wanted_options_count != 0 && offer_ref.wanted_options.is_null())
        || (offer_ref.item.stats_count != 0 && offer_ref.item.stats.is_null())
    {
        return DR_TRADE_BAD_ARGUMENT;
    }

    // Counting pass: validates all strings and determines the required size.
    let mut counter = Counter(0);
    if unsafe { write_offer(&mut counter, offer_ref) }.is_err() {
        if offer_ref.wanted.len == 0
            || !is_definition(unsafe { offer_ref.wanted_definition.bytes() })
        {
            return DR_TRADE_SELECT_ITEM;
        }
        return DR_TRADE_INVALID;
    }
    let needed = counter.0;
    unsafe { *required = needed };

    if output_capacity < needed {
        return DR_TRADE_OUTPUT_TOO_SMALL;
    }

    let output_slice = unsafe { core::slice::from_raw_parts_mut(output, output_capacity) };
    let mut writer = BufWriter::new(output_slice);
    match unsafe { write_offer(&mut writer, offer_ref) } {
        Ok(()) => DR_TRADE_OK,
        Err(()) => DR_TRADE_INVALID,
    }
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

#[cfg(test)]
mod tests {
    use super::{json, DrItemIn, DrOfferIn, DrPageOut, DrText, JsonNode};
    use std::vec::Vec;

    fn text(s: &str) -> DrText {
        DrText {
            data: s.as_ptr(),
            len: s.len(),
        }
    }

    fn parse_page(input: &str) -> Result<(DrPageOut, Vec<JsonNode>, Vec<u8>), i32> {
        let mut nodes = std::vec![JsonNode::empty(); json::JSON_NODE_LIMIT];
        let mut text_arena = std::vec![0u8; input.len() * 2 + 64];
        let mut page: DrPageOut = unsafe { core::mem::zeroed() };
        let status = unsafe {
            super::dr_trade_read_page(
                input.as_ptr(),
                input.len(),
                nodes.as_mut_ptr(),
                nodes.len(),
                text_arena.as_mut_ptr(),
                text_arena.len(),
                &mut page,
            )
        };
        if status == super::DR_TRADE_OK {
            Ok((page, nodes, text_arena))
        } else {
            Err(status)
        }
    }

    fn arena_text(arena: &[u8], r: super::DrTextRef) -> &[u8] {
        &arena[r.offset as usize..(r.offset + r.len) as usize]
    }

    fn write_json(offer: &DrOfferIn) -> Result<String, i32> {
        let mut counter = super::Counter(0);
        unsafe { super::write_offer(&mut counter, offer) }.map_err(|_| super::DR_TRADE_INVALID)?;
        let needed = counter.0;
        let mut buf = std::vec![0u8; needed];
        let mut writer = super::BufWriter::new(&mut buf);
        unsafe { super::write_offer(&mut writer, offer) }.map_err(|_| super::DR_TRADE_INVALID)?;
        Ok(String::from_utf8(buf).unwrap())
    }

    const VALID_ID: &str = "0123456789abcdef0123456789abcdef";
    const VALID_SIG: &str = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    const VALID_DEF: &str = "axiom.blade";
    const VALID_CURSOR: &str = "123.0123456789abcdef0123456789abcdef";

    fn make_offer() -> DrOfferIn {
        let stats = Box::leak(Box::new([
            text("+10 to damage"),
            text("+5% critical chance"),
        ]));
        DrOfferIn {
            id: text(VALID_ID),
            character: text("Hero"),
            wanted: text(""),
            item: DrItemIn {
                definition: text(VALID_DEF),
                name: text("Blade of the Axiom"),
                signature: text(VALID_SIG),
                stats: stats.as_ptr(),
                stats_count: stats.len(),
                roll_tier: 2,
            },
            revision: 0,
            closed: 0,
            wanted_definition: text(""),
            wanted_signature: text(""),
            wanted_options: core::ptr::null(),
            wanted_options_count: 0,
        }
    }

    #[test]
    fn read_page_valid_minimal() {
        let json = format!(
            r#"{{"offers":[{{"id":"{id}","character":"Hero","wanted":"","wantedDefinition":"","wantedSignature":"","revision":1,"closed":false,"item":null}}],"next":""}}"#,
            id = VALID_ID
        );
        let (page, _nodes, arena) = parse_page(&json).expect("valid page rejected");
        assert_eq!(page.offers_count, 1);
        assert_eq!(page.has_page_count, 0);
        assert_eq!(arena_text(&arena, page.offers[0].id), VALID_ID.as_bytes());
        assert_eq!(arena_text(&arena, page.offers[0].character), b"Hero");
        assert_eq!(page.offers[0].revision, 1);
        assert_eq!(page.offers[0].closed, 0);
        assert_eq!(page.offers[0].item.item_kind, 0);
        assert_eq!(arena_text(&arena, page.next), b"");
    }

    #[test]
    fn read_page_valid_full_item() {
        let json = format!(
            r#"{{"pageCount":3,"offers":[{{"id":"{id}","character":"Hero","wanted":"sword","wantedDefinition":"{def}","wantedSignature":"{sig}","revision":5,"closed":false,"wantedOptions":["+10 damage","Tier: 2","+5% crit"],"item":{{"definition":"{def}","name":"Blade","signature":"{sig}","rollTier":2,"stats":["+10 damage","+5% crit"]}}}}],"next":"{cursor}"}}"#,
            id = VALID_ID,
            def = VALID_DEF,
            sig = VALID_SIG,
            cursor = VALID_CURSOR
        );
        let (page, _nodes, arena) = parse_page(&json).expect("valid page rejected");
        assert_eq!(page.has_page_count, 1);
        assert_eq!(page.page_count, 3);
        assert_eq!(page.offers_count, 1);
        let offer = &page.offers[0];
        assert_eq!(offer.revision, 5);
        assert_eq!(arena_text(&arena, offer.wanted), b"sword");
        assert_eq!(
            arena_text(&arena, offer.wanted_definition),
            VALID_DEF.as_bytes()
        );
        assert_eq!(offer.wanted_options_count, 2); // "Tier: 2" filtered out
        assert_eq!(arena_text(&arena, offer.wanted_options[0]), b"+10 damage");
        assert_eq!(arena_text(&arena, offer.wanted_options[1]), b"+5% crit");
        assert_eq!(offer.item.item_kind, 1);
        assert_eq!(offer.item.roll_tier, 2);
        assert_eq!(offer.item.stats_count, 2);
        assert_eq!(arena_text(&arena, offer.item.stats[0]), b"+10 damage");
        assert_eq!(arena_text(&arena, page.next), VALID_CURSOR.as_bytes());
    }

    #[test]
    fn read_page_rejects_too_many_offers() {
        let row = format!(
            r#"{{"id":"{id}","character":"H","wanted":"","wantedDefinition":"","wantedSignature":"","revision":1,"closed":false,"item":null}}"#,
            id = VALID_ID
        );
        let offers: Vec<String> = (0..7).map(|_| row.clone()).collect();
        let json = format!(r#"{{"offers":[{}],"next":""}}"#, offers.join(","));
        assert!(matches!(parse_page(&json), Err(super::DR_TRADE_INVALID)));
    }

    #[test]
    fn read_page_rejects_duplicate_ids() {
        let row = format!(
            r#"{{"id":"{id}","character":"H","wanted":"","wantedDefinition":"","wantedSignature":"","revision":1,"closed":false,"item":null}}"#,
            id = VALID_ID
        );
        let json = format!(r#"{{"offers":[{row},{row}],"next":""}}"#);
        assert!(matches!(parse_page(&json), Err(super::DR_TRADE_INVALID)));
    }

    #[test]
    fn read_page_rejects_bad_cursor() {
        let json = format!(
            r#"{{"offers":[{{"id":"{id}","character":"H","wanted":"","wantedDefinition":"","wantedSignature":"","revision":1,"closed":false,"item":null}}],"next":"not-a-cursor"}}"#,
            id = VALID_ID
        );
        assert!(matches!(
            parse_page(&json),
            Err(super::DR_TRADE_INVALID_CURSOR)
        ));
    }

    #[test]
    fn read_page_rejects_bad_offer_validation() {
        // revision = 0 fails dr_offer (requires revision != 0).
        let json = format!(
            r#"{{"offers":[{{"id":"{id}","character":"H","wanted":"","wantedDefinition":"","wantedSignature":"","revision":0,"closed":false,"item":null}}],"next":""}}"#,
            id = VALID_ID
        );
        assert!(matches!(parse_page(&json), Err(super::DR_TRADE_INVALID)));
    }

    #[test]
    fn read_page_rejects_missing_item_field() {
        let json = format!(
            r#"{{"offers":[{{"id":"{id}","character":"H","wanted":"","wantedDefinition":"","wantedSignature":"","revision":1,"closed":false}}],"next":""}}"#,
            id = VALID_ID
        );
        assert!(matches!(parse_page(&json), Err(super::DR_TRADE_INVALID)));
    }

    // ------------------------------------------------------------------
    // Regression cases for the dr_offer parameter binding.
    //
    // Source/Rules/trade.rs dr_offer(id, revision, wanted, signature,
    // has_label) is called from Source/trade_auction.h line 108 as
    // dr_offer(id, revision, wantedDefinition, wantedSignature,
    // !wanted.empty()). The `wanted` parameter is therefore bound to
    // wantedDefinition, and dr_offer's signature condition
    // `(signature.len == 0 || (wanted.len != 0 && signature.hex(64)))`
    // requires wantedDefinition (not the wanted label) to be non-empty
    // when wantedSignature is present. These cases pin that behavior.
    // ------------------------------------------------------------------

    #[test]
    fn valid_offer_signature_requires_wanted_definition() {
        let id = VALID_ID.as_bytes();
        let sig = VALID_SIG.as_bytes();
        // Case A: label present, wantedDefinition empty, signature present
        // -> dr_offer rejects (signature requires wantedDefinition non-empty).
        assert!(!super::valid_offer(id, 1, b"", sig, true));
        // Case B (reverse): label empty, wantedDefinition present,
        // signature present -> rejected by the has_label condition.
        assert!(!super::valid_offer(id, 1, b"axiom.blade", sig, false));
        // Control: label + definition + signature all present -> accepted.
        assert!(super::valid_offer(id, 1, b"axiom.blade", sig, true));
        // Label only (no definition, no signature) -> accepted.
        assert!(super::valid_offer(id, 1, b"", b"", true));
        // Definition + label, no signature -> accepted.
        assert!(super::valid_offer(id, 1, b"axiom.blade", b"", true));
    }

    #[test]
    fn read_page_case_a_label_only_with_signature_rejected() {
        // wanted label non-empty, wantedDefinition empty, wantedSignature
        // present: dr_offer rejects because the signature condition keys
        // off wantedDefinition.
        let json = format!(
            r#"{{"offers":[{{"id":"{id}","character":"H","wanted":"sword","wantedDefinition":"","wantedSignature":"{sig}","revision":1,"closed":false,"item":null}}],"next":""}}"#,
            id = VALID_ID,
            sig = VALID_SIG
        );
        assert!(matches!(parse_page(&json), Err(super::DR_TRADE_INVALID)));
    }

    #[test]
    fn read_page_case_b_definition_without_label_rejected() {
        // wanted label empty, wantedDefinition present, signature present:
        // rejected because a present wantedDefinition requires the label.
        let json = format!(
            r#"{{"offers":[{{"id":"{id}","character":"H","wanted":"","wantedDefinition":"{def}","wantedSignature":"{sig}","revision":1,"closed":false,"item":null}}],"next":""}}"#,
            id = VALID_ID,
            def = VALID_DEF,
            sig = VALID_SIG
        );
        assert!(matches!(parse_page(&json), Err(super::DR_TRADE_INVALID)));
    }

    #[test]
    fn read_page_label_definition_signature_accepted() {
        // Control: label + definition + signature all present.
        let json = format!(
            r#"{{"offers":[{{"id":"{id}","character":"H","wanted":"sword","wantedDefinition":"{def}","wantedSignature":"{sig}","revision":1,"closed":false,"item":null}}],"next":""}}"#,
            id = VALID_ID,
            def = VALID_DEF,
            sig = VALID_SIG
        );
        assert!(parse_page(&json).is_ok());
    }

    #[test]
    fn write_closed_offer() {
        let mut offer = make_offer();
        offer.closed = 1;
        offer.revision = 7;
        let json = write_json(&offer).expect("write failed");
        assert_eq!(json, r#"{"revision":7,"closed":true}"#);
    }

    #[test]
    fn write_simple_wanted_null_match() {
        // wantedDefinition empty, item present (not wanted-only), wanted
        // empty, wantedSignature empty, no wantedOptions -> the C++ simple
        // branch. Expected value is assembled from fragments so the exact
        // byte sequence matches Source/trade_auction.h (verified separately
        // by differential testing against the C++ implementation).
        let offer = make_offer();
        let json = write_json(&offer).expect("write failed");
        let mut expected = String::from(r#"{"revision":0"#);
        expected.push_str(",\"wanted\":\"\"");
        expected.push_str(",\"match\":null");
        expected.push_str(r#","character":"Hero""#);
        expected.push_str(r#","item":{"definition":"axiom.blade""#);
        expected.push_str(r#","name":"Blade of the Axiom""#);
        expected.push_str(",\"signature\":\"");
        expected.push_str(VALID_SIG);
        expected.push('"');
        expected.push_str(",\"stats\":[");
        expected.push_str("\"+10 to damage\"");
        expected.push(',');
        expected.push_str("\"+5% critical chance\"");
        expected.push(']');
        expected.push_str(",\"rollTier\":2");
        expected.push_str("}}");
        assert_eq!(json, expected);
    }

    #[test]
    fn write_full_wanted_match() {
        let options = [text("+10 damage"), text("+5% crit")];
        let mut offer = make_offer();
        offer.wanted = text("sword");
        offer.wanted_definition = text(VALID_DEF);
        offer.wanted_signature = text(VALID_SIG);
        offer.wanted_options = options.as_ptr();
        offer.wanted_options_count = options.len();
        offer.revision = 3;
        let json = write_json(&offer).expect("write failed");
        let mut expected = String::from(r#"{"revision":3"#);
        expected.push_str(",\"wanted\":\"sword\"");
        expected.push_str(",\"match\":{\"definition\":\"axiom.blade\"");
        expected.push_str(",\"signature\":\"");
        expected.push_str(VALID_SIG);
        expected.push('"');
        expected.push_str(",\"options\":[");
        expected.push_str("\"+10 damage\"");
        expected.push(',');
        expected.push_str("\"+5% crit\"");
        expected.push_str("]}");
        expected.push('}');
        assert_eq!(json, expected);
    }

    #[test]
    fn write_wanted_only_item_null() {
        // item.definition empty -> WantedOnly() -> "item":null
        let mut offer = make_offer();
        offer.item.definition = text("");
        offer.wanted = text("sword");
        offer.wanted_definition = text(VALID_DEF);
        offer.wanted_signature = text(VALID_SIG);
        let json = write_json(&offer).expect("write failed");
        let mut expected = String::from(r#"{"revision":0"#);
        expected.push_str(",\"wanted\":\"sword\"");
        expected.push_str(",\"match\":{\"definition\":\"axiom.blade\"");
        expected.push_str(",\"signature\":\"");
        expected.push_str(VALID_SIG);
        expected.push('"');
        expected.push_str(",\"options\":[]");
        expected.push('}');
        expected.push_str(r#","character":"Hero""#);
        expected.push_str(",\"item\":null}");
        assert_eq!(json, expected);
    }

    #[test]
    fn write_rejects_invalid_wanted_definition() {
        let mut offer = make_offer();
        offer.wanted = text("sword");
        offer.wanted_definition = text("Invalid Definition!"); // '!' and uppercase
        offer.wanted_signature = text(VALID_SIG);
        assert_eq!(write_json(&offer), Err(super::DR_TRADE_INVALID));
    }

    #[test]
    fn write_rejects_control_characters() {
        let mut offer = make_offer();
        offer.character = text("Bad\x01Char");
        assert_eq!(write_json(&offer), Err(super::DR_TRADE_INVALID));
    }

    #[test]
    fn write_escapes_quotes_and_backslashes() {
        let mut offer = make_offer();
        offer.character = text("He said \"hi\"\\there");
        let json = write_json(&offer).expect("write failed");
        assert!(json.contains("\"character\":\"He said \\\"hi\\\"\\\\there\""));
    }

    #[test]
    fn ffi_write_offer_roundtrip() {
        let stats = [text("+10 to damage")];
        let offer = DrOfferIn {
            id: text(VALID_ID),
            character: text("Hero"),
            wanted: text(""),
            item: DrItemIn {
                definition: text(VALID_DEF),
                name: text("Blade"),
                signature: text(VALID_SIG),
                stats: stats.as_ptr(),
                stats_count: stats.len(),
                roll_tier: 0,
            },
            revision: 0,
            closed: 0,
            wanted_definition: text(""),
            wanted_signature: text(""),
            wanted_options: core::ptr::null(),
            wanted_options_count: 0,
        };
        let mut required: usize = 0;
        // First call with no output buffer: expect OUTPUT_TOO_SMALL + size.
        let status =
            unsafe { super::dr_trade_write_offer(&offer, core::ptr::null_mut(), 0, &mut required) };
        assert_eq!(status, super::DR_TRADE_OUTPUT_TOO_SMALL);
        assert!(required > 0);

        let mut buf = std::vec![0u8; required];
        let status = unsafe {
            super::dr_trade_write_offer(&offer, buf.as_mut_ptr(), buf.len(), &mut required)
        };
        assert_eq!(status, super::DR_TRADE_OK);
        let json = String::from_utf8(buf).unwrap();
        assert!(json.starts_with("{\"revision\":0,"));
        assert!(json.contains("\"item\":{\"definition\":\"axiom.blade\""));
    }

    #[test]
    fn ffi_read_page_status_codes() {
        let json = format!(
            r#"{{"offers":[{{"id":"{id}","character":"H","wanted":"","wantedDefinition":"","wantedSignature":"","revision":1,"closed":false,"item":null}}],"next":""}}"#,
            id = VALID_ID
        );
        let mut nodes = std::vec![JsonNode::empty(); 8]; // too small
        let mut arena = std::vec![0u8; 64];
        let mut page: DrPageOut = unsafe { core::mem::zeroed() };
        let status = unsafe {
            super::dr_trade_read_page(
                json.as_ptr(),
                json.len(),
                nodes.as_mut_ptr(),
                nodes.len(),
                arena.as_mut_ptr(),
                arena.len(),
                &mut page,
            )
        };
        // Should fail with node capacity or invalid, not crash.
        assert!(status != super::DR_TRADE_OK);
    }
}
