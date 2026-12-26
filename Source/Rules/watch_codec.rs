//! Pure, allocation-free local watch-list codecs.
//!
//! This is the Rust counterpart of `TradeAuction::LocalRoll` and the JSON
//! portions of `TradeAuction::LocalWatchList` in `Source/trade_auction_watch.h`.
//! It uses the sibling `super::json` DOM and borrows every input for one
//! synchronous call. Parsed strings are copied into caller-provided fixed
//! output records; serialized JSON is written to a caller-provided buffer.
//!
//! Filesystem access, file locking, pending-file handling and atomic rename
//! deliberately remain in the C++ caller. The generated C++ alias and armor
//! tables are represented by optional callbacks in `DrWatchHooks`; without
//! those callbacks definitions are used unchanged and an absent defense is 0.

use super::json::{self, valid_text, Dom, JsonNode, JsonType, JSON_NO_NODE};
use core::ffi::c_void;

// ---------------------------------------------------------------------------
// Status codes and limits (keep in sync with Source/watch_rules.h)
// ---------------------------------------------------------------------------

pub const DR_WATCH_OK: i32 = 0;
pub const DR_WATCH_INVALID: i32 = -1;
pub const DR_WATCH_NODE_CAPACITY: i32 = -2;
pub const DR_WATCH_TEXT_CAPACITY: i32 = -3;
pub const DR_WATCH_BAD_ARGUMENT: i32 = -4;
pub const DR_WATCH_OUTPUT_TOO_SMALL: i32 = -5;
pub const DR_WATCH_TOO_LARGE: i32 = -6;
/// Positive callback result: the armor table has no entry for this roll.
pub const DR_WATCH_ARMOR_NOT_FOUND: i32 = 1;

pub const MAX_WATCHES: usize = 12;
pub const MAX_EFFECTS: usize = 24;
pub const MAX_LABELS: usize = 8;
pub const DEFINITION_LIMIT: usize = 192;
pub const EFFECT_LIMIT: usize = 64;
pub const LABEL_LIMIT: usize = 192;
pub const WATCH_BODY_LIMIT: usize = 65_536;
pub const MAX_DEFENSE: u32 = 65_535;

// ---------------------------------------------------------------------------
// C ABI types
// ---------------------------------------------------------------------------

/// A borrowed pointer+length byte string. A zero length permits a null data
/// pointer; a nonzero length requires a valid readable pointer.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct DrWatchText {
    pub data: *const u8,
    pub len: usize,
}

impl DrWatchText {
    pub const fn empty() -> Self {
        Self {
            data: core::ptr::null(),
            len: 0,
        }
    }
}

/// Fixed-size output storage for a canonical definition (at most 192 bytes).
#[repr(C)]
#[derive(Clone, Copy)]
pub struct DrWatchDefinitionOut {
    pub data: [u8; DEFINITION_LIMIT],
    pub len: u32,
}

impl DrWatchDefinitionOut {
    pub const fn empty() -> Self {
        Self {
            data: [0; DEFINITION_LIMIT],
            len: 0,
        }
    }
}

/// Fixed-size output storage for one effect (exactly 64 bytes when valid).
#[repr(C)]
#[derive(Clone, Copy)]
pub struct DrWatchEffectOut {
    pub data: [u8; EFFECT_LIMIT],
    pub len: u32,
}

impl DrWatchEffectOut {
    pub const fn empty() -> Self {
        Self {
            data: [0; EFFECT_LIMIT],
            len: 0,
        }
    }
}

/// Fixed-size output storage for one label (at most 192 bytes).
#[repr(C)]
#[derive(Clone, Copy)]
pub struct DrWatchLabelOut {
    pub data: [u8; LABEL_LIMIT],
    pub len: u32,
}

impl DrWatchLabelOut {
    pub const fn empty() -> Self {
        Self {
            data: [0; LABEL_LIMIT],
            len: 0,
        }
    }
}

/// Input roll used by validation and Save. `effects` points to an array of
/// `effects_count` DrWatchText values; labels are supplied on DrWatchIn.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct DrWatchRollIn {
    pub definition: DrWatchText,
    pub tier: u32,
    pub quality: u32,
    pub defense: u32,
    pub effects: *const DrWatchText,
    pub effects_count: usize,
}

/// Input watch used by Save.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct DrWatchIn {
    pub roll: DrWatchRollIn,
    pub labels: *const DrWatchText,
    pub labels_count: usize,
}

/// Input list used by Save. The array contains `watches_count` DrWatchIn
/// values and is borrowed only for the duration of the call. Save preserves
/// input order and does not deduplicate; Open performs first-roll-wins dedup.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct DrWatchListIn {
    pub watches: *const DrWatchIn,
    pub watches_count: usize,
}

/// Optional alias canonicalization callback. On DR_WATCH_OK, `canonical` must
/// contain a pointer+length view valid for the duration of the outer codec
/// call; the codec copies it immediately after the callback returns. Returning
/// any nonzero value rejects the input. The callback must return the final
/// canonical definition, not an intermediate alias.
pub type DrWatchCanonicalizeFn = unsafe extern "C" fn(
    context: *mut c_void,
    definition: *const DrWatchText,
    canonical: *mut DrWatchText,
) -> i32;

/// Optional armor-rating callback. It receives the canonical definition. Return
/// DR_WATCH_OK and set `defense` when found, DR_WATCH_ARMOR_NOT_FOUND when there
/// is no entry, or DR_WATCH_INVALID to reject the document. A missing callback
/// has the same result as DR_WATCH_ARMOR_NOT_FOUND.
pub type DrWatchArmorRatingFn = unsafe extern "C" fn(
    context: *mut c_void,
    definition: *const DrWatchText,
    tier: u32,
    quality: u32,
    defense: *mut u32,
) -> i32;

/// Optional hooks supplied by the integration layer. A null hooks pointer, or
/// null callback fields, disables the corresponding hook.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct DrWatchHooks {
    pub context: *mut c_void,
    pub canonicalize: Option<DrWatchCanonicalizeFn>,
    pub armor_rating: Option<DrWatchArmorRatingFn>,
}

/// Fixed-size output roll. String bytes are owned by this record, not by the
/// JSON text arena. `effects_count` entries of `effects` are valid.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct DrWatchRollOut {
    pub definition: DrWatchDefinitionOut,
    pub tier: u32,
    pub quality: u32,
    pub defense: u32,
    pub effects: [DrWatchEffectOut; MAX_EFFECTS],
    pub effects_count: u32,
}

impl DrWatchRollOut {
    pub const fn empty() -> Self {
        Self {
            definition: DrWatchDefinitionOut::empty(),
            tier: 0,
            quality: 0,
            defense: 0,
            effects: [DrWatchEffectOut::empty(); MAX_EFFECTS],
            effects_count: 0,
        }
    }
}

/// Fixed-size output watch. Labels retain their input order; no sorting or
/// deduplication is performed on labels. `labels_count` entries are valid.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct DrWatchOut {
    pub roll: DrWatchRollOut,
    pub labels: [DrWatchLabelOut; MAX_LABELS],
    pub labels_count: u32,
}

impl DrWatchOut {
    pub const fn empty() -> Self {
        Self {
            roll: DrWatchRollOut::empty(),
            labels: [DrWatchLabelOut::empty(); MAX_LABELS],
            labels_count: 0,
        }
    }
}

/// Fixed-size output list. `watches_count` entries of `watches` are valid.
/// `ready` is 1 after a successful open and after dr_watch_list_init (including
/// an empty list), and 0 for DrWatchListOut::empty or after failure. Use
/// dr_watch_list_init for a missing file.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct DrWatchListOut {
    pub watches: [DrWatchOut; MAX_WATCHES],
    pub watches_count: u32,
    pub ready: u32,
}

#[cfg(test)]
impl DrWatchListOut {
    pub const fn empty() -> Self {
        Self {
            watches: [DrWatchOut::empty(); MAX_WATCHES],
            watches_count: 0,
            ready: 0,
        }
    }
}

const _: () = {
    assert!(core::mem::size_of::<DrWatchText>() == 2 * core::mem::size_of::<usize>());
    assert!(core::mem::size_of::<DrWatchDefinitionOut>() == DEFINITION_LIMIT + 4);
    assert!(core::mem::size_of::<DrWatchEffectOut>() == EFFECT_LIMIT + 4);
    assert!(core::mem::size_of::<DrWatchLabelOut>() == LABEL_LIMIT + 4);
    assert!(
        core::mem::size_of::<DrWatchRollOut>()
            == core::mem::size_of::<DrWatchDefinitionOut>()
                + 3 * 4
                + MAX_EFFECTS * core::mem::size_of::<DrWatchEffectOut>()
                + 4
    );
    assert!(
        core::mem::size_of::<DrWatchOut>()
            == core::mem::size_of::<DrWatchRollOut>()
                + MAX_LABELS * core::mem::size_of::<DrWatchLabelOut>()
                + 4
    );
    assert!(
        core::mem::size_of::<DrWatchListOut>()
            == MAX_WATCHES * core::mem::size_of::<DrWatchOut>() + 2 * 4
    );
};

// ---------------------------------------------------------------------------
// Text and roll validation
// ---------------------------------------------------------------------------

use super::trade::{definition as is_definition, hex};

fn is_effect(text: &[u8]) -> bool {
    text.len() == EFFECT_LIMIT && hex(text)
}

/// # Safety
/// `text.data` must be readable for `text.len` bytes when len is nonzero.
unsafe fn text_bytes(text: &DrWatchText) -> Option<&[u8]> {
    if text.len == 0 {
        return Some(&[]);
    }
    if text.data.is_null() {
        return None;
    }
    Some(unsafe { core::slice::from_raw_parts(text.data, text.len) })
}

fn definition_bytes(value: &DrWatchDefinitionOut) -> Option<&[u8]> {
    value.data.get(..value.len as usize)
}

fn effect_bytes(value: &DrWatchEffectOut) -> Option<&[u8]> {
    value.data.get(..value.len as usize)
}

fn label_bytes(value: &DrWatchLabelOut) -> Option<&[u8]> {
    value.data.get(..value.len as usize)
}

/// Copy a string into fixed storage, clearing the old contents first.
fn copy_bytes<const N: usize>(source: &[u8], destination: &mut [u8; N], length: &mut u32) -> bool {
    if source.len() > N || source.len() > u32::MAX as usize {
        return false;
    }
    for byte in destination.iter_mut() {
        *byte = 0;
    }
    for (destination, source) in destination.iter_mut().zip(source.iter()) {
        *destination = *source;
    }
    *length = source.len() as u32;
    true
}

/// Apply the optional alias hook and copy the result into fixed storage.
/// The input is checked with the same Text(...,192) rule as the C++ Open.
fn canonicalize_definition(
    input: &DrWatchText,
    hooks: Option<&DrWatchHooks>,
) -> Result<DrWatchDefinitionOut, ()> {
    if input.len > DEFINITION_LIMIT {
        return Err(());
    }
    let source = unsafe { text_bytes(input) }.ok_or(())?;
    if !valid_text(source, DEFINITION_LIMIT, false) {
        return Err(());
    }

    let mut mapped = DrWatchText::empty();
    let canonical = if let Some(hooks) = hooks {
        if let Some(callback) = hooks.canonicalize {
            let status = unsafe { callback(hooks.context, input, &mut mapped) };
            if status != DR_WATCH_OK || mapped.len > DEFINITION_LIMIT {
                return Err(());
            }
            mapped
        } else {
            *input
        }
    } else {
        *input
    };
    let canonical = unsafe { text_bytes(&canonical) }.ok_or(())?;
    if !is_definition(canonical) {
        return Err(());
    }
    let mut result = DrWatchDefinitionOut::empty();
    if !copy_bytes(canonical, &mut result.data, &mut result.len) {
        return Err(());
    }
    Ok(result)
}

/// A checked, allocation-free view of a sequence of strings.
trait TextAt {
    fn count(&self) -> usize;
    fn get(&self, index: usize) -> Option<&[u8]>;
}

#[derive(Clone, Copy)]
struct InputTexts<'a>(&'a [DrWatchText]);

impl TextAt for InputTexts<'_> {
    fn count(&self) -> usize {
        self.0.len()
    }

    fn get(&self, index: usize) -> Option<&[u8]> {
        let text = self.0.get(index)?;
        // InputTexts is private and is constructed only by input_texts after
        // checking the pointer array and each nonzero data pointer.
        unsafe { text_bytes(text) }
    }
}

struct OutputEffects<'a>(&'a [DrWatchEffectOut]);

impl TextAt for OutputEffects<'_> {
    fn count(&self) -> usize {
        self.0.len()
    }

    fn get(&self, index: usize) -> Option<&[u8]> {
        effect_bytes(self.0.get(index)?)
    }
}

struct OutputLabels<'a>(&'a [DrWatchLabelOut]);

impl TextAt for OutputLabels<'_> {
    fn count(&self) -> usize {
        self.0.len()
    }

    fn get(&self, index: usize) -> Option<&[u8]> {
        label_bytes(self.0.get(index)?)
    }
}

/// Mirror of LocalRoll::Valid. Effects are non-decreasing (std::is_sorted in
/// the C++ code permits equal adjacent effects), and labels are not involved.
fn valid_roll<S: TextAt>(
    definition: &[u8],
    tier: u32,
    quality: u32,
    defense: u32,
    effects: &S,
) -> bool {
    if !is_definition(definition)
        || !(1..=3).contains(&tier)
        || (quality != 5 && quality != 7)
        || defense > MAX_DEFENSE
    {
        return false;
    }
    let count = effects.count();
    if count == 0 || count > MAX_EFFECTS {
        return false;
    }
    let mut previous: &[u8] = &[];
    for index in 0..count {
        let Some(effect) = effects.get(index) else {
            return false;
        };
        if !is_effect(effect) || previous > effect {
            return false;
        }
        previous = effect;
    }
    true
}

/// Labels retain their order and duplicates; each is a nonempty Text(...,192).
fn valid_labels<S: TextAt>(labels: &S) -> bool {
    let count = labels.count();
    if count > MAX_LABELS {
        return false;
    }
    for index in 0..count {
        let Some(label) = labels.get(index) else {
            return false;
        };
        if !valid_text(label, LABEL_LIMIT, false) {
            return false;
        }
    }
    true
}

// ---------------------------------------------------------------------------
fn armor_defense(
    hooks: Option<&DrWatchHooks>,
    definition: &DrWatchDefinitionOut,
    tier: u32,
    quality: u32,
) -> Result<u32, i32> {
    let Some(hooks) = hooks else {
        return Ok(0);
    };
    let Some(callback) = hooks.armor_rating else {
        return Ok(0);
    };
    let bytes = definition_bytes(definition).ok_or(DR_WATCH_INVALID)?;
    let view = DrWatchText {
        data: bytes.as_ptr(),
        len: bytes.len(),
    };
    let mut defense = 0u32;
    let status = unsafe { callback(hooks.context, &view, tier, quality, &mut defense) };
    match status {
        DR_WATCH_OK => {
            if defense > MAX_DEFENSE {
                Err(DR_WATCH_INVALID)
            } else {
                Ok(defense)
            }
        }
        DR_WATCH_ARMOR_NOT_FOUND => Ok(0),
        _ => Err(DR_WATCH_INVALID),
    }
}

// ---------------------------------------------------------------------------
// Open / parse
// ---------------------------------------------------------------------------

fn read_watch(
    dom: &Dom,
    row_index: u32,
    hooks: Option<&DrWatchHooks>,
    output: &mut DrWatchOut,
) -> Result<(), i32> {
    if dom.node(row_index).ok_or(DR_WATCH_INVALID)?.kind != JsonType::Object {
        return Err(DR_WATCH_INVALID);
    }
    *output = DrWatchOut::empty();

    let definition_index = dom
        .require_child(row_index, b"definition", JsonType::String)
        .map_err(|_| DR_WATCH_INVALID)?;
    let definition_source = dom
        .string_bytes(definition_index, DEFINITION_LIMIT)
        .map_err(|_| DR_WATCH_INVALID)?;
    let definition_input = DrWatchText {
        data: definition_source.as_ptr(),
        len: definition_source.len(),
    };
    let definition =
        canonicalize_definition(&definition_input, hooks).map_err(|_| DR_WATCH_INVALID)?;

    let tier_index = dom
        .require_child(row_index, b"tier", JsonType::Number)
        .map_err(|_| DR_WATCH_INVALID)?;
    let tier = dom.integer(tier_index, 3).map_err(|_| DR_WATCH_INVALID)? as u32;
    if tier == 0 {
        return Err(DR_WATCH_INVALID);
    }
    let quality_index = dom
        .require_child(row_index, b"quality", JsonType::Number)
        .map_err(|_| DR_WATCH_INVALID)?;
    let quality = dom
        .integer(quality_index, 7)
        .map_err(|_| DR_WATCH_INVALID)? as u32;

    let defense = if let Some(index) = dom.find_child(row_index, b"defense") {
        dom.integer(index, MAX_DEFENSE as u64)
            .map_err(|_| DR_WATCH_INVALID)? as u32
    } else {
        armor_defense(hooks, &definition, tier, quality)?
    };

    let effects_index = dom
        .require_child(row_index, b"effects", JsonType::Array)
        .map_err(|_| DR_WATCH_INVALID)?;
    let effects_node = dom.node(effects_index).ok_or(DR_WATCH_INVALID)?;
    let effects_count = effects_node.child_count as usize;
    if effects_count > MAX_EFFECTS {
        return Err(DR_WATCH_INVALID);
    }
    output.roll.definition = definition;
    output.roll.tier = tier;
    output.roll.quality = quality;
    output.roll.defense = defense;
    output.roll.effects_count = effects_count as u32;
    let mut current = effects_node.first_child;
    for index in 0..effects_count {
        let effect = dom
            .string_bytes(current, EFFECT_LIMIT)
            .map_err(|_| DR_WATCH_INVALID)?;
        let slot = output.roll.effects.get_mut(index).ok_or(DR_WATCH_INVALID)?;
        if !copy_bytes(effect, &mut slot.data, &mut slot.len) {
            return Err(DR_WATCH_INVALID);
        }
        current = dom.node(current).ok_or(DR_WATCH_INVALID)?.next_sibling;
    }
    if current != JSON_NO_NODE {
        return Err(DR_WATCH_INVALID);
    }

    let labels_index = dom
        .require_child(row_index, b"labels", JsonType::Array)
        .map_err(|_| DR_WATCH_INVALID)?;
    let labels_node = dom.node(labels_index).ok_or(DR_WATCH_INVALID)?;
    let labels_count = labels_node.child_count as usize;
    if labels_count > MAX_LABELS {
        return Err(DR_WATCH_INVALID);
    }
    let mut current = labels_node.first_child;
    for index in 0..labels_count {
        let label = dom
            .string_bytes(current, LABEL_LIMIT)
            .map_err(|_| DR_WATCH_INVALID)?;
        let slot = output.labels.get_mut(index).ok_or(DR_WATCH_INVALID)?;
        if !copy_bytes(label, &mut slot.data, &mut slot.len) {
            return Err(DR_WATCH_INVALID);
        }
        current = dom.node(current).ok_or(DR_WATCH_INVALID)?.next_sibling;
    }
    if current != JSON_NO_NODE {
        return Err(DR_WATCH_INVALID);
    }

    let effect_slice = output
        .roll
        .effects
        .get(..effects_count)
        .ok_or(DR_WATCH_INVALID)?;
    let label_slice = output.labels.get(..labels_count).ok_or(DR_WATCH_INVALID)?;
    let definition_bytes = definition_bytes(&output.roll.definition).ok_or(DR_WATCH_INVALID)?;
    if !valid_roll(
        definition_bytes,
        tier,
        quality,
        defense,
        &OutputEffects(effect_slice),
    ) || !valid_labels(&OutputLabels(label_slice))
    {
        return Err(DR_WATCH_INVALID);
    }
    output.labels_count = labels_count as u32;
    Ok(())
}

/// Compare rolls exactly as LocalRoll::operator== does. Labels deliberately do
/// not participate, so the first row supplies the labels for a duplicate roll.
fn rolls_equal(a: &DrWatchRollOut, b: &DrWatchRollOut) -> bool {
    if a.tier != b.tier || a.quality != b.quality || a.defense != b.defense {
        return false;
    }
    let (Some(a_definition), Some(b_definition)) = (
        definition_bytes(&a.definition),
        definition_bytes(&b.definition),
    ) else {
        return false;
    };
    if a_definition != b_definition {
        return false;
    }
    let a_count = a.effects_count as usize;
    let b_count = b.effects_count as usize;
    if a_count != b_count || a_count > MAX_EFFECTS {
        return false;
    }
    for index in 0..a_count {
        let (Some(a_effect), Some(b_effect)) = (a.effects.get(index), b.effects.get(index)) else {
            return false;
        };
        let (Some(a_effect), Some(b_effect)) = (effect_bytes(a_effect), effect_bytes(b_effect))
        else {
            return false;
        };
        if a_effect != b_effect {
            return false;
        }
    }
    true
}

fn read_list(
    dom: &Dom,
    root: u32,
    hooks: Option<&DrWatchHooks>,
    output: &mut DrWatchListOut,
) -> Result<(), i32> {
    if dom.node(root).ok_or(DR_WATCH_INVALID)?.kind != JsonType::Object {
        return Err(DR_WATCH_INVALID);
    }
    let version = dom
        .require_child(root, b"version", JsonType::Number)
        .map_err(|_| DR_WATCH_INVALID)?;
    if dom.integer(version, 1).map_err(|_| DR_WATCH_INVALID)? != 1 {
        return Err(DR_WATCH_INVALID);
    }
    let rows_index = dom
        .require_child(root, b"watches", JsonType::Array)
        .map_err(|_| DR_WATCH_INVALID)?;
    let rows = dom.node(rows_index).ok_or(DR_WATCH_INVALID)?;
    let row_count = rows.child_count as usize;
    // This limit applies to raw rows before duplicate removal, as in Open.
    if row_count > MAX_WATCHES {
        return Err(DR_WATCH_INVALID);
    }

    let mut current = rows.first_child;
    let mut count = 0usize;
    for _ in 0..row_count {
        if current == JSON_NO_NODE {
            return Err(DR_WATCH_INVALID);
        }
        if count >= MAX_WATCHES {
            return Err(DR_WATCH_INVALID);
        }
        let (previous, remaining) = output
            .watches
            .split_at_mut_checked(count)
            .ok_or(DR_WATCH_INVALID)?;
        let slot = remaining.first_mut().ok_or(DR_WATCH_INVALID)?;
        read_watch(dom, current, hooks, slot)?;
        if !previous
            .iter()
            .any(|entry| rolls_equal(&entry.roll, &slot.roll))
        {
            count = count.checked_add(1).ok_or(DR_WATCH_INVALID)?;
        }
        current = dom.node(current).ok_or(DR_WATCH_INVALID)?.next_sibling;
    }
    if current != JSON_NO_NODE {
        return Err(DR_WATCH_INVALID);
    }
    output.watches_count = count as u32;
    output.ready = 1;
    Ok(())
}

// ---------------------------------------------------------------------------
// Save serialization
// ---------------------------------------------------------------------------

trait Out {
    fn push(&mut self, bytes: &[u8]) -> Result<(), i32>;
    fn push_u32(&mut self, value: u32) -> Result<(), i32>;
}

struct Counter(usize);

impl Out for Counter {
    fn push(&mut self, bytes: &[u8]) -> Result<(), i32> {
        self.0 = self.0.checked_add(bytes.len()).ok_or(DR_WATCH_INVALID)?;
        Ok(())
    }

    fn push_u32(&mut self, value: u32) -> Result<(), i32> {
        let mut digits = 1usize;
        let mut value = value;
        while value >= 10 {
            value /= 10;
            digits += 1;
        }
        self.0 = self.0.checked_add(digits).ok_or(DR_WATCH_INVALID)?;
        Ok(())
    }
}

struct BufWriter<'a> {
    buffer: &'a mut [u8],
    position: usize,
}

impl<'a> BufWriter<'a> {
    fn new(buffer: &'a mut [u8]) -> Self {
        Self {
            buffer,
            position: 0,
        }
    }
}

impl Out for BufWriter<'_> {
    fn push(&mut self, bytes: &[u8]) -> Result<(), i32> {
        let end = self
            .position
            .checked_add(bytes.len())
            .ok_or(DR_WATCH_INVALID)?;
        let destination = self
            .buffer
            .get_mut(self.position..end)
            .ok_or(DR_WATCH_INVALID)?;
        if destination.len() != bytes.len() {
            return Err(DR_WATCH_INVALID);
        }
        for (destination, source) in destination.iter_mut().zip(bytes.iter()) {
            *destination = *source;
        }
        self.position = end;
        Ok(())
    }

    fn push_u32(&mut self, value: u32) -> Result<(), i32> {
        let mut digits = [0u8; 10];
        let mut length = 0usize;
        let mut value = value;
        loop {
            let slot = digits.get_mut(length).ok_or(DR_WATCH_INVALID)?;
            *slot = b'0' + (value % 10) as u8;
            length += 1;
            value /= 10;
            if value == 0 {
                break;
            }
        }
        for index in 0..length {
            let digit = digits.get(length - 1 - index).ok_or(DR_WATCH_INVALID)?;
            self.push(&[*digit])?;
        }
        Ok(())
    }
}

fn quote<W: Out>(writer: &mut W, text: &[u8]) -> Result<(), i32> {
    writer.push(b"\"")?;
    for &byte in text {
        if byte < 32 || byte == 127 {
            return Err(DR_WATCH_INVALID);
        }
        if byte == b'"' || byte == b'\\' {
            writer.push(b"\\")?;
        }
        writer.push(&[byte])?;
    }
    writer.push(b"\"")
}

fn write_lines<W: Out, S: TextAt>(writer: &mut W, lines: &S) -> Result<(), i32> {
    writer.push(b"[")?;
    for index in 0..lines.count() {
        if index != 0 {
            writer.push(b",")?;
        }
        let line = lines.get(index).ok_or(DR_WATCH_INVALID)?;
        quote(writer, line)?;
    }
    writer.push(b"]")
}

#[derive(Clone, Copy)]
struct PreparedWatch<'a> {
    definition: DrWatchDefinitionOut,
    tier: u32,
    quality: u32,
    defense: u32,
    effects: InputTexts<'a>,
    labels: InputTexts<'a>,
}

struct PreparedList<'a> {
    watches: [Option<PreparedWatch<'a>>; MAX_WATCHES],
    count: usize,
}

impl<'a> PreparedList<'a> {
    fn empty() -> Self {
        Self {
            watches: [None; MAX_WATCHES],
            count: 0,
        }
    }
}

unsafe fn input_texts<'a>(
    pointer: *const DrWatchText,
    count: usize,
    count_limit: usize,
    text_limit: usize,
) -> Result<InputTexts<'a>, i32> {
    if count > count_limit {
        return Err(DR_WATCH_INVALID);
    }
    if count == 0 {
        return Ok(InputTexts(&[]));
    }
    if pointer.is_null() {
        return Err(DR_WATCH_BAD_ARGUMENT);
    }
    let texts = unsafe { core::slice::from_raw_parts(pointer, count) };
    for text in texts {
        if text.len > text_limit {
            return Err(DR_WATCH_INVALID);
        }
        if text.len != 0 && text.data.is_null() {
            return Err(DR_WATCH_BAD_ARGUMENT);
        }
    }
    Ok(InputTexts(texts))
}

unsafe fn input_watches<'a>(
    pointer: *const DrWatchIn,
    count: usize,
) -> Result<&'a [DrWatchIn], i32> {
    if count > MAX_WATCHES {
        return Err(DR_WATCH_INVALID);
    }
    if count == 0 {
        return Ok(&[]);
    }
    if pointer.is_null() {
        return Err(DR_WATCH_BAD_ARGUMENT);
    }
    Ok(unsafe { core::slice::from_raw_parts(pointer, count) })
}

/// Validate and canonicalize a Save input once. The resulting fixed array lets
/// counting and writing use exactly the same bytes even if a hook is stateful.
fn prepare_list<'a>(
    list: &'a DrWatchListIn,
    hooks: Option<&DrWatchHooks>,
    prepared: &mut PreparedList<'a>,
) -> Result<(), i32> {
    let watches = unsafe { input_watches(list.watches, list.watches_count)? };
    for index in 0..watches.len() {
        let watch = watches.get(index).ok_or(DR_WATCH_INVALID)?;
        if watch.roll.definition.len > DEFINITION_LIMIT {
            return Err(DR_WATCH_INVALID);
        }
        if watch.roll.definition.len != 0 && watch.roll.definition.data.is_null() {
            return Err(DR_WATCH_BAD_ARGUMENT);
        }
        let effects = unsafe {
            input_texts(
                watch.roll.effects,
                watch.roll.effects_count,
                MAX_EFFECTS,
                EFFECT_LIMIT,
            )?
        };
        let labels =
            unsafe { input_texts(watch.labels, watch.labels_count, MAX_LABELS, LABEL_LIMIT)? };
        let definition =
            canonicalize_definition(&watch.roll.definition, hooks).map_err(|_| DR_WATCH_INVALID)?;
        let definition_bytes = definition_bytes(&definition).ok_or(DR_WATCH_INVALID)?;
        if !valid_roll(
            definition_bytes,
            watch.roll.tier,
            watch.roll.quality,
            watch.roll.defense,
            &effects,
        ) || !valid_labels(&labels)
        {
            return Err(DR_WATCH_INVALID);
        }
        let slot = prepared.watches.get_mut(index).ok_or(DR_WATCH_INVALID)?;
        *slot = Some(PreparedWatch {
            definition,
            tier: watch.roll.tier,
            quality: watch.roll.quality,
            defense: watch.roll.defense,
            effects,
            labels,
        });
        prepared.count = prepared.count.checked_add(1).ok_or(DR_WATCH_INVALID)?;
    }
    Ok(())
}

fn write_prepared<W: Out>(writer: &mut W, list: &PreparedList) -> Result<(), i32> {
    writer.push(b"{\"version\":1,\"watches\":[")?;
    for index in 0..list.count {
        let watch = list
            .watches
            .get(index)
            .and_then(|watch| *watch)
            .ok_or(DR_WATCH_INVALID)?;
        if index != 0 {
            writer.push(b",")?;
        }
        writer.push(b"{\"definition\":")?;
        quote(
            writer,
            definition_bytes(&watch.definition).ok_or(DR_WATCH_INVALID)?,
        )?;
        writer.push(b",\"tier\":")?;
        writer.push_u32(watch.tier)?;
        writer.push(b",\"quality\":")?;
        writer.push_u32(watch.quality)?;
        writer.push(b",\"defense\":")?;
        writer.push_u32(watch.defense)?;
        writer.push(b",\"effects\":")?;
        write_lines(writer, &watch.effects)?;
        writer.push(b",\"labels\":")?;
        write_lines(writer, &watch.labels)?;
        writer.push(b"}")?;
    }
    writer.push(b"]}\n")
}

// ---------------------------------------------------------------------------
// FFI entry points
// ---------------------------------------------------------------------------

unsafe fn mut_slice<'a, T>(pointer: *mut T, length: usize) -> &'a mut [T] {
    if length == 0 {
        &mut []
    } else {
        unsafe { core::slice::from_raw_parts_mut(pointer, length) }
    }
}

/// Initialize an empty, ready list for the missing-file case.
///
/// # Safety
/// `output` must be valid for writes.
#[no_mangle]
pub unsafe extern "C" fn dr_watch_list_init(output: *mut DrWatchListOut) -> i32 {
    if output.is_null() {
        return DR_WATCH_BAD_ARGUMENT;
    }
    unsafe {
        core::ptr::write_bytes(output, 0, 1);
        (*output).ready = 1;
    }
    DR_WATCH_OK
}

#[no_mangle]
pub extern "C" fn dr_watch_list_out_size() -> usize {
    core::mem::size_of::<DrWatchListOut>()
}

#[no_mangle]
pub extern "C" fn dr_watch_watch_out_size() -> usize {
    core::mem::size_of::<DrWatchOut>()
}

#[no_mangle]
pub extern "C" fn dr_watch_roll_out_size() -> usize {
    core::mem::size_of::<DrWatchRollOut>()
}

/// Validate one LocalRoll without canonicalizing it.
///
/// Returns DR_WATCH_OK for a valid roll, DR_WATCH_INVALID for invalid data,
/// and DR_WATCH_BAD_ARGUMENT for a null roll or nested nonzero null view.
///
/// # Safety
/// `roll` and all pointer+length views in it must satisfy their contracts for
/// the duration of this call.
#[no_mangle]
pub unsafe extern "C" fn dr_watch_roll_valid(roll: *const DrWatchRollIn) -> i32 {
    if roll.is_null() {
        return DR_WATCH_BAD_ARGUMENT;
    }
    let roll = unsafe { &*roll };
    if roll.definition.len > DEFINITION_LIMIT {
        return DR_WATCH_INVALID;
    }
    if roll.definition.len != 0 && roll.definition.data.is_null() {
        return DR_WATCH_BAD_ARGUMENT;
    }
    let effects =
        match unsafe { input_texts(roll.effects, roll.effects_count, MAX_EFFECTS, EFFECT_LIMIT) } {
            Ok(effects) => effects,
            Err(status) => return status,
        };
    let definition = match unsafe { text_bytes(&roll.definition) } {
        Some(definition) => definition,
        None => return DR_WATCH_BAD_ARGUMENT,
    };
    if valid_roll(definition, roll.tier, roll.quality, roll.defense, &effects) {
        DR_WATCH_OK
    } else {
        DR_WATCH_INVALID
    }
}

/// Parse one watchlist.json document into caller-owned fixed records.
///
/// The source limit is 65,536 bytes (the C++ Open limit), rather than the
/// generic JSON reader's larger body limit. On success all strings in `output`
/// are copied into its fixed arrays; the source and text arena need not remain
/// alive afterward. On failure `output` is reset to an empty, not-ready list.
///
/// # Safety
/// `source` must be valid for `source_len` bytes. Nonzero-capacity `nodes` and
/// `text` pointers must be valid for their capacities, `output` must be valid
/// for writes, and hooks must satisfy their callback contracts. These storage
/// regions must not overlap. No input pointer is retained after return.
#[no_mangle]
pub unsafe extern "C" fn dr_watch_open(
    source: *const u8,
    source_len: usize,
    nodes: *mut JsonNode,
    node_capacity: usize,
    text: *mut u8,
    text_capacity: usize,
    hooks: *const DrWatchHooks,
    output: *mut DrWatchListOut,
) -> i32 {
    if output.is_null() {
        return DR_WATCH_BAD_ARGUMENT;
    }
    // Zero the caller's storage in place. A full temporary exceeds the x86 stack probe threshold.
    unsafe { core::ptr::write_bytes(output, 0, 1) };
    if (source_len != 0 && source.is_null())
        || (node_capacity != 0 && nodes.is_null())
        || (text_capacity != 0 && text.is_null())
    {
        return DR_WATCH_BAD_ARGUMENT;
    }
    if source_len == 0 {
        return DR_WATCH_INVALID;
    }
    if source_len > WATCH_BODY_LIMIT {
        return DR_WATCH_TOO_LARGE;
    }
    let source_slice = unsafe { core::slice::from_raw_parts(source, source_len) };
    let nodes_slice = unsafe { mut_slice(nodes, node_capacity) };
    let text_slice = unsafe { mut_slice(text, text_capacity) };
    let document = match json::parse_json(source_slice, nodes_slice, text_slice) {
        Ok(document) => document,
        Err(json::JsonError::Invalid) => return DR_WATCH_INVALID,
        Err(json::JsonError::NodeCapacity) => return DR_WATCH_NODE_CAPACITY,
        Err(json::JsonError::TextCapacity) => return DR_WATCH_TEXT_CAPACITY,
    };
    let dom = Dom {
        nodes: nodes_slice,
        text: text_slice,
    };
    let hooks_ref = if hooks.is_null() {
        None
    } else {
        Some(unsafe { &*hooks })
    };
    match read_list(&dom, document.root, hooks_ref, unsafe { &mut *output }) {
        Ok(()) => DR_WATCH_OK,
        Err(status) => {
            unsafe { core::ptr::write_bytes(output, 0, 1) };
            status
        }
    }
}

/// Serialize a watch list using the exact LocalWatchList::Save field order,
/// quoting and trailing newline. A null output with zero capacity is a sizing
/// call: on valid input it returns DR_WATCH_OUTPUT_TOO_SMALL and sets `required`
/// to the exact byte count (including the final newline, excluding any NUL).
/// `required` is zero on argument or validation failure.
///
/// # Safety
/// `list`, its nested arrays and all DrWatchText views must be valid for reads.
/// `required` must be valid for writes. `output` must be valid for
/// `output_capacity` bytes when non-null and capacity is nonzero. Input and
/// output/required storage must not overlap. Hooks, when supplied, must satisfy
/// their callback contracts; Save invokes each hook at most once per input.
#[no_mangle]
pub unsafe extern "C" fn dr_watch_save(
    list: *const DrWatchListIn,
    hooks: *const DrWatchHooks,
    output: *mut u8,
    output_capacity: usize,
    required: *mut usize,
) -> i32 {
    if required.is_null() {
        return DR_WATCH_BAD_ARGUMENT;
    }
    unsafe { *required = 0 };
    if list.is_null() || (output_capacity != 0 && output.is_null()) {
        return DR_WATCH_BAD_ARGUMENT;
    }
    let list_ref = unsafe { &*list };
    let hooks_ref = if hooks.is_null() {
        None
    } else {
        Some(unsafe { &*hooks })
    };
    let mut prepared = PreparedList::empty();
    if let Err(status) = prepare_list(list_ref, hooks_ref, &mut prepared) {
        return status;
    }
    let mut counter = Counter(0);
    if let Err(status) = write_prepared(&mut counter, &prepared) {
        return status;
    }
    let needed = counter.0;
    unsafe { *required = needed };
    if output_capacity < needed {
        return DR_WATCH_OUTPUT_TOO_SMALL;
    }
    let output_slice = unsafe { mut_slice(output, output_capacity) };
    let mut writer = BufWriter::new(output_slice);
    match write_prepared(&mut writer, &prepared) {
        Ok(()) => DR_WATCH_OK,
        Err(status) => status,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::vec::Vec;

    const DEFINITION: &str = "axiom.blade";
    const ALIAS: &str = "alias.blade";
    const EFFECT_A: &str = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    const EFFECT_B: &str = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";

    fn text(value: &str) -> DrWatchText {
        DrWatchText {
            data: value.as_ptr(),
            len: value.len(),
        }
    }

    fn parse(
        input: &str,
        hooks: Option<&DrWatchHooks>,
    ) -> Result<(DrWatchListOut, Vec<JsonNode>, Vec<u8>), i32> {
        let mut nodes = std::vec![JsonNode::empty(); json::JSON_NODE_LIMIT];
        let mut arena = std::vec![0u8; input.len().max(1)];
        let mut output = DrWatchListOut::empty();
        let hooks_pointer = hooks.map_or(core::ptr::null(), |hooks| hooks as *const _);
        let status = unsafe {
            dr_watch_open(
                input.as_ptr(),
                input.len(),
                nodes.as_mut_ptr(),
                nodes.len(),
                arena.as_mut_ptr(),
                arena.len(),
                hooks_pointer,
                &mut output,
            )
        };
        if status == DR_WATCH_OK {
            Ok((output, nodes, arena))
        } else {
            Err(status)
        }
    }

    fn write(list: &DrWatchListIn, hooks: Option<&DrWatchHooks>) -> Result<String, i32> {
        let hooks_pointer = hooks.map_or(core::ptr::null(), |hooks| hooks as *const _);
        let mut required = 0usize;
        let status =
            unsafe { dr_watch_save(list, hooks_pointer, core::ptr::null_mut(), 0, &mut required) };
        if status != DR_WATCH_OUTPUT_TOO_SMALL {
            return Err(status);
        }
        let mut buffer = std::vec![0u8; required];
        let status = unsafe {
            dr_watch_save(
                list,
                hooks_pointer,
                buffer.as_mut_ptr(),
                buffer.len(),
                &mut required,
            )
        };
        if status != DR_WATCH_OK {
            return Err(status);
        }
        Ok(String::from_utf8(buffer).unwrap())
    }

    unsafe extern "C" fn canonicalize_alias(
        _context: *mut c_void,
        definition: *const DrWatchText,
        canonical: *mut DrWatchText,
    ) -> i32 {
        if definition.is_null() || canonical.is_null() {
            return DR_WATCH_INVALID;
        }
        let definition = unsafe { &*definition };
        let source = match unsafe { text_bytes(definition) } {
            Some(source) => source,
            None => return DR_WATCH_INVALID,
        };
        let result = if source == ALIAS.as_bytes() {
            text(DEFINITION)
        } else {
            *definition
        };
        unsafe { *canonical = result };
        DR_WATCH_OK
    }

    unsafe extern "C" fn armor_rating(
        _context: *mut c_void,
        _definition: *const DrWatchText,
        _tier: u32,
        _quality: u32,
        defense: *mut u32,
    ) -> i32 {
        if defense.is_null() {
            return DR_WATCH_INVALID;
        }
        unsafe { *defense = 123 };
        DR_WATCH_OK
    }

    fn hooks() -> DrWatchHooks {
        DrWatchHooks {
            context: core::ptr::null_mut(),
            canonicalize: Some(canonicalize_alias),
            armor_rating: Some(armor_rating),
        }
    }

    fn input_watch<'a>(effects: &'a [DrWatchText], labels: &'a [DrWatchText]) -> DrWatchIn {
        DrWatchIn {
            roll: DrWatchRollIn {
                definition: text(DEFINITION),
                tier: 1,
                quality: 5,
                defense: 0,
                effects: effects.as_ptr(),
                effects_count: effects.len(),
            },
            labels: labels.as_ptr(),
            labels_count: labels.len(),
        }
    }

    #[test]
    fn roll_validation_checks_order_hex_and_limits() {
        let effects = [text(EFFECT_A), text(EFFECT_B)];
        let labels = [text("label")];
        let watch = input_watch(&effects, &labels);
        assert_eq!(unsafe { dr_watch_roll_valid(&watch.roll) }, DR_WATCH_OK);

        let reversed = [text(EFFECT_B), text(EFFECT_A)];
        let watch = input_watch(&reversed, &labels);
        assert_eq!(
            unsafe { dr_watch_roll_valid(&watch.roll) },
            DR_WATCH_INVALID
        );

        let duplicate = [text(EFFECT_A), text(EFFECT_A)];
        let watch = input_watch(&duplicate, &labels);
        assert_eq!(unsafe { dr_watch_roll_valid(&watch.roll) }, DR_WATCH_OK);

        let bad_hex = [text("not-a-hex-effect")];
        let watch = input_watch(&bad_hex, &labels);
        assert_eq!(
            unsafe { dr_watch_roll_valid(&watch.roll) },
            DR_WATCH_INVALID
        );
    }

    #[test]
    fn open_canonicalizes_and_deduplicates_by_roll_only() {
        let row = format!(
            "{{\"definition\":\"{alias}\",\"tier\":1,\"quality\":5,\"effects\":[\"{a}\",\"{b}\"],\"labels\":[\"first\"]}}",
            alias = ALIAS,
            a = EFFECT_A,
            b = EFFECT_B
        );
        let duplicate = format!(
            "{{\"definition\":\"{definition}\",\"tier\":1,\"quality\":5,\"defense\":123,\"effects\":[\"{a}\",\"{b}\"],\"labels\":[\"second\"]}}",
            definition = DEFINITION,
            a = EFFECT_A,
            b = EFFECT_B
        );
        let input = format!(
            "{{\"version\":1,\"watches\":[{row},{duplicate}]}}",
            row = row,
            duplicate = duplicate
        );
        let hooks = hooks();
        let (output, _nodes, _arena) = parse(&input, Some(&hooks)).unwrap();
        assert_eq!(output.ready, 1);
        assert_eq!(output.watches_count, 1);
        let watch = &output.watches[0];
        assert_eq!(
            definition_bytes(&watch.roll.definition),
            Some(DEFINITION.as_bytes())
        );
        assert_eq!(watch.roll.defense, 123);
        assert_eq!(watch.labels_count, 1);
        assert_eq!(label_bytes(&watch.labels[0]), Some(b"first".as_slice()));
    }

    #[test]
    fn open_rejects_unsorted_effects_and_excess_raw_rows() {
        let unsorted = format!(
            "{{\"version\":1,\"watches\":[{{\"definition\":\"{definition}\",\"tier\":1,\"quality\":5,\"effects\":[\"{b}\",\"{a}\"],\"labels\":[]}}]}}",
            definition = DEFINITION,
            a = EFFECT_A,
            b = EFFECT_B
        );
        assert!(matches!(parse(&unsorted, None), Err(DR_WATCH_INVALID)));

        let row = format!(
            "{{\"definition\":\"{definition}\",\"tier\":1,\"quality\":5,\"effects\":[\"{a}\"],\"labels\":[]}}",
            definition = DEFINITION,
            a = EFFECT_A
        );
        let rows = std::vec![row; MAX_WATCHES + 1].join(",");
        let input = format!("{{\"version\":1,\"watches\":[{rows}]}}");
        assert!(matches!(parse(&input, None), Err(DR_WATCH_INVALID)));
    }

    #[test]
    fn save_matches_field_order_quoting_and_newline() {
        let effects = [text(EFFECT_A), text(EFFECT_B)];
        let labels = [text("z-last"), text("label \"one\"\\path")];
        let watch = input_watch(&effects, &labels);
        let list = DrWatchListIn {
            watches: &watch,
            watches_count: 1,
        };
        let json = write(&list, None).unwrap();
        let expected = format!(
            "{{\"version\":1,\"watches\":[{{\"definition\":\"{definition}\",\"tier\":1,\"quality\":5,\"defense\":0,\"effects\":[\"{a}\",\"{b}\"],\"labels\":[\"z-last\",\"label \\\"one\\\"\\\\path\"]}}]}}\n",
            definition = DEFINITION,
            a = EFFECT_A,
            b = EFFECT_B
        );
        assert_eq!(json, expected);
    }

    #[test]
    fn empty_save_and_output_sizing_are_exact() {
        let list = DrWatchListIn {
            watches: core::ptr::null(),
            watches_count: 0,
        };
        let json = write(&list, None).unwrap();
        assert_eq!(json, "{\"version\":1,\"watches\":[]}\n");

        let mut required = 0usize;
        let status = unsafe {
            dr_watch_save(
                &list,
                core::ptr::null(),
                core::ptr::null_mut(),
                0,
                &mut required,
            )
        };
        assert_eq!(status, DR_WATCH_OUTPUT_TOO_SMALL);
        assert_eq!(required, json.len());
        let mut short = std::vec![0u8; required - 1];
        let status = unsafe {
            dr_watch_save(
                &list,
                core::ptr::null(),
                short.as_mut_ptr(),
                short.len(),
                &mut required,
            )
        };
        assert_eq!(status, DR_WATCH_OUTPUT_TOO_SMALL);
    }

    #[test]
    fn missing_file_initialization_and_bad_arguments() {
        let mut output = DrWatchListOut::empty();
        assert_eq!(unsafe { dr_watch_list_init(&mut output) }, DR_WATCH_OK);
        assert_eq!(output.ready, 1);
        assert_eq!(output.watches_count, 0);
        assert_eq!(
            unsafe { dr_watch_list_init(core::ptr::null_mut()) },
            DR_WATCH_BAD_ARGUMENT
        );
        assert_eq!(
            unsafe {
                dr_watch_open(
                    core::ptr::null(),
                    0,
                    core::ptr::null_mut(),
                    0,
                    core::ptr::null_mut(),
                    0,
                    core::ptr::null(),
                    &mut output,
                )
            },
            DR_WATCH_INVALID
        );
        assert_eq!(output.ready, 0);
    }
}
