//! Allocation-free JSON reader compatible with `Leaderboard::Json::Reader`.
//!
//! The C entry point borrows all input and output storage. Scalar text and
//! decoded object keys are copied into one caller-provided byte arena; the
//! input is not retained after the call.

pub const JSON_BODY_LIMIT: usize = 128 * 1024;
pub const JSON_STRING_LIMIT: usize = 512;
pub const JSON_NODE_LIMIT: usize = 8192;
pub const JSON_DEPTH_LIMIT: usize = 8;
pub const JSON_ARRAY_LIMIT: usize = 512;
pub const JSON_OBJECT_LIMIT: usize = 64;
pub const JSON_NUMBER_LIMIT: usize = 32;

pub const JSON_NO_NODE: u32 = u32::MAX;
pub const JSON_NO_KEY: u32 = u32::MAX;
pub const JSON_NO_TEXT: u32 = u32::MAX;

pub const DR_JSON_OK: i32 = 0;
pub const DR_JSON_INVALID: i32 = -1;
pub const DR_JSON_NODE_CAPACITY: i32 = -2;
pub const DR_JSON_TEXT_CAPACITY: i32 = -3;
pub const DR_JSON_BAD_ARGUMENT: i32 = -4;

#[repr(u32)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum JsonType {
    Null = 0,
    Bool = 1,
    Number = 2,
    String = 3,
    Array = 4,
    Object = 5,
}

/// A value in the DOM. All offsets are byte offsets into the text arena;
/// child and sibling values are indices into the caller-provided node array.
#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct JsonNode {
    pub kind: JsonType,
    pub text_offset: u32,
    pub text_len: u32,
    /// Object children have a decoded key here. Other nodes use JSON_NO_KEY.
    pub key_offset: u32,
    pub key_len: u32,
    pub first_child: u32,
    pub next_sibling: u32,
    pub child_count: u32,
}

impl JsonNode {
    pub const fn empty() -> Self {
        Self {
            kind: JsonType::Null,
            text_offset: JSON_NO_TEXT,
            text_len: 0,
            key_offset: JSON_NO_KEY,
            key_len: 0,
            first_child: JSON_NO_NODE,
            next_sibling: JSON_NO_NODE,
            child_count: 0,
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct JsonDocument {
    pub root: u32,
    pub node_count: u32,
    pub text_len: u32,
}

impl JsonDocument {
    pub const fn empty() -> Self {
        Self {
            root: JSON_NO_NODE,
            node_count: 0,
            text_len: 0,
        }
    }
}

const _: () = {
    assert!(core::mem::size_of::<JsonType>() == 4);
    assert!(core::mem::size_of::<JsonNode>() == 32);
    assert!(core::mem::size_of::<JsonDocument>() == 12);
};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum JsonError {
    Invalid,
    NodeCapacity,
    TextCapacity,
}

impl JsonError {
    fn status(self) -> i32 {
        match self {
            Self::Invalid => DR_JSON_INVALID,
            Self::NodeCapacity => DR_JSON_NODE_CAPACITY,
            Self::TextCapacity => DR_JSON_TEXT_CAPACITY,
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub(super) struct TextSpan {
    pub(super) offset: u32,
    pub(super) len: u32,
}

pub(super) fn valid_text(s: &[u8], limit: usize, optional: bool) -> bool {
    (optional || !s.is_empty()) && s.len() <= limit && s.iter().all(|&b| b >= 32 && b != 127)
}

// Checked views into the parser-owned node and text buffers.
pub(super) struct Dom<'a> {
    pub(super) nodes: &'a [JsonNode],
    pub(super) text: &'a [u8],
}

impl<'a> Dom<'a> {
    pub(super) fn node(&self, index: u32) -> Option<&'a JsonNode> {
        self.nodes.get(index as usize)
    }

    pub(super) fn text_ref(&self, node: &JsonNode) -> Option<TextSpan> {
        if node.text_offset == JSON_NO_TEXT {
            return None;
        }
        Some(TextSpan {
            offset: node.text_offset,
            len: node.text_len,
        })
    }

    pub(super) fn slice(&self, r: TextSpan) -> Option<&'a [u8]> {
        let start = r.offset as usize;
        let end = start.checked_add(r.len as usize)?;
        self.text.get(start..end)
    }

    fn key_slice<'b>(&'b self, node: &JsonNode) -> Option<&'b [u8]> {
        if node.key_offset == JSON_NO_KEY {
            return None;
        }
        let start = node.key_offset as usize;
        let end = start.checked_add(node.key_len as usize)?;
        self.text.get(start..end)
    }

    pub(super) fn find_child(&self, object_index: u32, key: &[u8]) -> Option<u32> {
        let node = self.node(object_index)?;
        if node.kind != JsonType::Object {
            return None;
        }
        let mut current = node.first_child;
        for _ in 0..self.nodes.len() {
            if current == JSON_NO_NODE {
                break;
            }
            let child = self.node(current)?;
            if let Some(k) = self.key_slice(child) {
                if k == key {
                    return Some(current);
                }
            }
            current = child.next_sibling;
        }
        None
    }

    pub(super) fn require_child(
        &self,
        object_index: u32,
        key: &[u8],
        expected: JsonType,
    ) -> Result<u32, ()> {
        let index = self.find_child(object_index, key).ok_or(())?;
        let node = self.node(index).ok_or(())?;
        if node.kind != expected {
            return Err(());
        }
        Ok(index)
    }

    /// Validate a String node and return its text-arena reference.
    pub(super) fn string_ref(
        &self,
        index: u32,
        limit: usize,
        allow_empty: bool,
    ) -> Result<TextSpan, ()> {
        let node = self.node(index).ok_or(())?;
        if node.kind != JsonType::String {
            return Err(());
        }
        let r = self.text_ref(node).ok_or(())?;
        let text = self.slice(r).ok_or(())?;
        if !valid_text(text, limit, allow_empty) {
            return Err(());
        }
        Ok(r)
    }

    pub(super) fn string_bytes(&self, index: u32, limit: usize) -> Result<&'a [u8], ()> {
        self.slice(self.string_ref(index, limit, false)?).ok_or(())
    }

    /// Parse a Number node as a non-negative integer within `limit`.
    pub(super) fn integer(&self, index: u32, limit: u64) -> Result<u64, ()> {
        let node = self.node(index).ok_or(())?;
        if node.kind != JsonType::Number {
            return Err(());
        }
        let r = self.text_ref(node).ok_or(())?;
        let text = self.slice(r).ok_or(())?;
        if text.is_empty() || text.len() > 20 {
            return Err(());
        }
        let mut value: u64 = 0;
        for &b in text {
            if !b.is_ascii_digit() {
                return Err(());
            }
            value = value
                .checked_mul(10)
                .and_then(|v| v.checked_add((b - b'0') as u64))
                .ok_or(())?;
        }
        if value > limit {
            return Err(());
        }
        Ok(value)
    }

    pub(super) fn bool_value(&self, index: u32) -> Result<bool, ()> {
        let node = self.node(index).ok_or(())?;
        if node.kind != JsonType::Bool {
            return Err(());
        }
        let r = self.text_ref(node).ok_or(())?;
        match self.slice(r) {
            Some(b"true") => Ok(true),
            Some(b"false") => Ok(false),
            _ => Err(()),
        }
    }

    pub(super) fn refs_equal(&self, a: TextSpan, b: TextSpan) -> bool {
        if a.offset == b.offset && a.len == b.len {
            return true;
        }
        match (self.slice(a), self.slice(b)) {
            (Some(sa), Some(sb)) => sa == sb,
            _ => false,
        }
    }
}

fn copy_bytes(destination: &mut [u8], source: &[u8]) -> bool {
    if destination.len() != source.len() {
        return false;
    }
    for (destination, source) in destination.iter_mut().zip(source.iter()) {
        *destination = *source;
    }
    true
}

fn push_bytes(
    out: &mut [u8; JSON_STRING_LIMIT],
    len: &mut usize,
    bytes: &[u8],
) -> Result<(), JsonError> {
    let end = (*len).checked_add(bytes.len()).ok_or(JsonError::Invalid)?;
    if end > JSON_STRING_LIMIT {
        return Err(JsonError::Invalid);
    }
    let destination = out.get_mut(*len..end).ok_or(JsonError::Invalid)?;
    if !copy_bytes(destination, bytes) {
        return Err(JsonError::Invalid);
    }
    *len = end;
    Ok(())
}

fn push_codepoint(
    out: &mut [u8; JSON_STRING_LIMIT],
    len: &mut usize,
    code: u32,
) -> Result<(), JsonError> {
    if code > 0x10ffff || (0xd800..=0xdfff).contains(&code) {
        return Err(JsonError::Invalid);
    }
    if code >= 0x10000 {
        push_bytes(
            out,
            len,
            &[
                (0xf0 | (code >> 18)) as u8,
                (0x80 | ((code >> 12) & 63)) as u8,
                (0x80 | ((code >> 6) & 63)) as u8,
                (0x80 | (code & 63)) as u8,
            ],
        )
    } else if code >= 0x800 {
        push_bytes(
            out,
            len,
            &[
                (0xe0 | (code >> 12)) as u8,
                (0x80 | ((code >> 6) & 63)) as u8,
                (0x80 | (code & 63)) as u8,
            ],
        )
    } else if code >= 0x80 {
        push_bytes(
            out,
            len,
            &[(0xc0 | (code >> 6)) as u8, (0x80 | (code & 63)) as u8],
        )
    } else {
        push_bytes(out, len, &[code as u8])
    }
}

struct Parser<'a> {
    source: &'a [u8],
    nodes: &'a mut [JsonNode],
    text: &'a mut [u8],
    cursor: usize,
    node_count: usize,
    text_len: usize,
}

impl<'a> Parser<'a> {
    fn space(&mut self) {
        while let Some(&byte) = self.source.get(self.cursor) {
            match byte {
                b' ' | b'\n' | b'\r' | b'\t' => self.cursor += 1,
                _ => break,
            }
        }
    }

    fn eat(&mut self, expected: u8) -> bool {
        self.space();
        if self.source.get(self.cursor) == Some(&expected) {
            self.cursor += 1;
            true
        } else {
            false
        }
    }

    fn source_byte(&self, index: usize) -> Result<u8, JsonError> {
        self.source.get(index).copied().ok_or(JsonError::Invalid)
    }

    fn source_pair(&self, index: usize, first: u8, second: u8) -> bool {
        let next = index.checked_add(1).and_then(|i| self.source.get(i));
        match (self.source.get(index), next) {
            (Some(&actual_first), Some(&actual_second)) => {
                actual_first == first && actual_second == second
            }
            _ => false,
        }
    }

    fn hex(&mut self) -> Result<u32, JsonError> {
        if self.source.len().saturating_sub(self.cursor) < 4 {
            return Err(JsonError::Invalid);
        }
        let mut value = 0u32;
        for _ in 0..4 {
            let c = self.source_byte(self.cursor)?;
            self.cursor += 1;
            let digit = match c {
                b'0'..=b'9' => (c - b'0') as u32,
                b'a'..=b'f' => (c - b'a' + 10) as u32,
                b'A'..=b'F' => (c - b'A' + 10) as u32,
                _ => return Err(JsonError::Invalid),
            };
            value = value * 16 + digit;
        }
        Ok(value)
    }

    fn append_bytes(&mut self, bytes: &[u8]) -> Result<TextSpan, JsonError> {
        let start = self.text_len;
        let end = start
            .checked_add(bytes.len())
            .ok_or(JsonError::TextCapacity)?;
        if end > self.text.len()
            || end > u32::MAX as usize
            || start >= JSON_NO_TEXT as usize
            || bytes.len() > u32::MAX as usize
        {
            return Err(JsonError::TextCapacity);
        }
        let destination = self
            .text
            .get_mut(start..end)
            .ok_or(JsonError::TextCapacity)?;
        if !copy_bytes(destination, bytes) {
            return Err(JsonError::TextCapacity);
        }
        self.text_len = end;
        Ok(TextSpan {
            offset: start as u32,
            len: bytes.len() as u32,
        })
    }

    fn append_source(&mut self, start: usize, len: usize) -> Result<TextSpan, JsonError> {
        let source_end = start.checked_add(len).ok_or(JsonError::Invalid)?;
        if source_end > self.source.len() {
            return Err(JsonError::Invalid);
        }
        let output_start = self.text_len;
        let output_end = output_start
            .checked_add(len)
            .ok_or(JsonError::TextCapacity)?;
        if output_end > self.text.len()
            || output_end > u32::MAX as usize
            || output_start >= JSON_NO_TEXT as usize
            || len > u32::MAX as usize
        {
            return Err(JsonError::TextCapacity);
        }
        let source_bytes = self
            .source
            .get(start..source_end)
            .ok_or(JsonError::Invalid)?;
        let destination = self
            .text
            .get_mut(output_start..output_end)
            .ok_or(JsonError::TextCapacity)?;
        if !copy_bytes(destination, source_bytes) {
            return Err(JsonError::TextCapacity);
        }
        self.text_len = output_end;
        Ok(TextSpan {
            offset: output_start as u32,
            len: len as u32,
        })
    }

    fn read_string(&mut self) -> Result<TextSpan, JsonError> {
        if !self.eat(b'"') {
            return Err(JsonError::Invalid);
        }
        let mut out = [0u8; JSON_STRING_LIMIT];
        let mut len = 0usize;
        while self.cursor < self.source.len() {
            let character_start = self.cursor;
            let mut c = self.source_byte(self.cursor)?;
            self.cursor += 1;
            if c == b'"' {
                let decoded = out.get(..len).ok_or(JsonError::Invalid)?;
                return self.append_bytes(decoded);
            }
            if c < 32 {
                return Err(JsonError::Invalid);
            }
            if c == b'\\' {
                if self.cursor == self.source.len() {
                    return Err(JsonError::Invalid);
                }
                c = self.source_byte(self.cursor)?;
                self.cursor += 1;
                if c == b'u' {
                    let mut code = self.hex()?;
                    if (0xd800..=0xdbff).contains(&code) {
                        if self.source.len().saturating_sub(self.cursor) < 6
                            || !self.source_pair(self.cursor, b'\\', b'u')
                        {
                            return Err(JsonError::Invalid);
                        }
                        self.cursor += 2;
                        let low = self.hex()?;
                        if !(0xdc00..=0xdfff).contains(&low) {
                            return Err(JsonError::Invalid);
                        }
                        code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
                    } else if (0xdc00..=0xdfff).contains(&code) {
                        return Err(JsonError::Invalid);
                    }
                    push_codepoint(&mut out, &mut len, code)?;
                } else {
                    let decoded = match c {
                        b'b' => 0x08,
                        b'f' => 0x0c,
                        b'n' => b'\n',
                        b'r' => b'\r',
                        b't' => b'\t',
                        b'"' | b'\\' | b'/' => c,
                        _ => return Err(JsonError::Invalid),
                    };
                    push_bytes(&mut out, &mut len, &[decoded])?;
                }
            } else if c < 128 {
                push_bytes(&mut out, &mut len, &[c])?;
            } else {
                let first = c;
                let count: usize = match first {
                    0xc2..=0xdf => 1,
                    0xe0..=0xef => 2,
                    0xf0..=0xf4 => 3,
                    _ => return Err(JsonError::Invalid),
                };
                if self.source.len().saturating_sub(self.cursor) < count {
                    return Err(JsonError::Invalid);
                }
                let mut code = (first as u32) & ((1u32 << (6 - count)) - 1);
                for _ in 0..count {
                    let next = self.source_byte(self.cursor)?;
                    self.cursor += 1;
                    if next & 0xc0 != 0x80 {
                        return Err(JsonError::Invalid);
                    }
                    code = (code << 6) | (next & 0x3f) as u32;
                }
                if (count == 2 && code < 0x800)
                    || (count == 3 && code < 0x10000)
                    || code > 0x10ffff
                    || (0xd800..=0xdfff).contains(&code)
                    || first < 0xc2
                {
                    return Err(JsonError::Invalid);
                }
                let sequence = self
                    .source
                    .get(character_start..self.cursor)
                    .ok_or(JsonError::Invalid)?;
                push_bytes(&mut out, &mut len, sequence)?;
            }
        }
        Err(JsonError::Invalid)
    }

    fn matches(&self, word: &[u8]) -> bool {
        let end = self.cursor.saturating_add(word.len());
        self.source.get(self.cursor..end) == Some(word)
    }

    fn read_literal(
        &mut self,
        index: usize,
        kind: JsonType,
        word: &[u8],
    ) -> Result<Option<u32>, JsonError> {
        if !self.matches(word) {
            return Ok(None);
        }
        self.cursor += word.len();
        let span = self.append_bytes(word)?;
        let node = self.nodes.get_mut(index).ok_or(JsonError::Invalid)?;
        node.kind = kind;
        node.text_offset = span.offset;
        node.text_len = span.len;
        Ok(Some(index as u32))
    }

    fn read_number(&mut self, index: usize) -> Result<u32, JsonError> {
        let start = self.cursor;
        if self.source_byte(self.cursor)? == b'-' {
            self.cursor += 1;
        }
        if self.cursor == self.source.len() {
            return Err(JsonError::Invalid);
        }
        if self.source_byte(self.cursor)? == b'0' {
            self.cursor += 1;
        } else {
            if !(b'1'..=b'9').contains(&self.source_byte(self.cursor)?) {
                return Err(JsonError::Invalid);
            }
            while let Some(&byte) = self.source.get(self.cursor) {
                if !byte.is_ascii_digit() {
                    break;
                }
                self.cursor += 1;
            }
        }
        if self.source.get(self.cursor).copied() == Some(b'.') {
            self.cursor += 1;
            let begin = self.cursor;
            while let Some(&byte) = self.source.get(self.cursor) {
                if !byte.is_ascii_digit() {
                    break;
                }
                self.cursor += 1;
            }
            if begin == self.cursor {
                return Err(JsonError::Invalid);
            }
        }
        if matches!(self.source.get(self.cursor).copied(), Some(b'e' | b'E')) {
            self.cursor += 1;
            if matches!(self.source.get(self.cursor).copied(), Some(b'+' | b'-')) {
                self.cursor += 1;
            }
            let begin = self.cursor;
            while let Some(&byte) = self.source.get(self.cursor) {
                if !byte.is_ascii_digit() {
                    break;
                }
                self.cursor += 1;
            }
            if begin == self.cursor {
                return Err(JsonError::Invalid);
            }
        }
        let len = self.cursor.checked_sub(start).ok_or(JsonError::Invalid)?;
        if len > JSON_NUMBER_LIMIT {
            return Err(JsonError::Invalid);
        }
        let span = self.append_source(start, len)?;
        let node = self.nodes.get_mut(index).ok_or(JsonError::Invalid)?;
        node.kind = JsonType::Number;
        node.text_offset = span.offset;
        node.text_len = span.len;
        Ok(index as u32)
    }

    fn child_count(&self, parent: usize) -> Result<usize, JsonError> {
        Ok(self
            .nodes
            .get(parent)
            .ok_or(JsonError::Invalid)?
            .child_count as usize)
    }

    fn text_eq(&self, a: TextSpan, b: TextSpan) -> Result<bool, JsonError> {
        if a.len != b.len {
            return Ok(false);
        }
        let a_start = a.offset as usize;
        let b_start = b.offset as usize;
        let a_end = a_start
            .checked_add(a.len as usize)
            .ok_or(JsonError::Invalid)?;
        let b_end = b_start
            .checked_add(b.len as usize)
            .ok_or(JsonError::Invalid)?;
        match (self.text.get(a_start..a_end), self.text.get(b_start..b_end)) {
            (Some(a), Some(b)) => Ok(a == b),
            _ => Err(JsonError::Invalid),
        }
    }

    fn key_exists(&self, first: u32, key: TextSpan) -> Result<bool, JsonError> {
        let mut current = first;
        while current != JSON_NO_NODE {
            let node = self.nodes.get(current as usize).ok_or(JsonError::Invalid)?;
            if node.key_offset != JSON_NO_KEY {
                let other = TextSpan {
                    offset: node.key_offset,
                    len: node.key_len,
                };
                if self.text_eq(other, key)? {
                    return Ok(true);
                }
            }
            current = node.next_sibling;
        }
        Ok(false)
    }

    fn attach(&mut self, parent: usize, child: u32, last: &mut u32) -> Result<(), JsonError> {
        let first = self
            .nodes
            .get(parent)
            .ok_or(JsonError::Invalid)?
            .first_child;
        if first == JSON_NO_NODE {
            self.nodes
                .get_mut(parent)
                .ok_or(JsonError::Invalid)?
                .first_child = child;
        } else {
            let previous = *last;
            if previous == JSON_NO_NODE {
                return Err(JsonError::Invalid);
            }
            self.nodes
                .get_mut(previous as usize)
                .ok_or(JsonError::Invalid)?
                .next_sibling = child;
        }
        let count = self.child_count(parent)?;
        self.nodes
            .get_mut(parent)
            .ok_or(JsonError::Invalid)?
            .child_count = count as u32 + 1;
        *last = child;
        Ok(())
    }

    fn read_array(&mut self, parent: usize, depth: usize) -> Result<(), JsonError> {
        if self.eat(b']') {
            return Ok(());
        }
        let mut last = JSON_NO_NODE;
        loop {
            if self.child_count(parent)? >= JSON_ARRAY_LIMIT {
                return Err(JsonError::Invalid);
            }
            let child = self.read_value(depth + 1, None)?;
            self.attach(parent, child, &mut last)?;
            if self.eat(b',') {
                continue;
            }
            if !self.eat(b']') {
                return Err(JsonError::Invalid);
            }
            return Ok(());
        }
    }

    fn read_object(&mut self, parent: usize, depth: usize) -> Result<(), JsonError> {
        if self.eat(b'}') {
            return Ok(());
        }
        let mut last = JSON_NO_NODE;
        loop {
            // Keys are decoded into the text arena, not into value nodes.
            let key = self.read_string()?;
            if !self.eat(b':') || self.child_count(parent)? >= JSON_OBJECT_LIMIT {
                return Err(JsonError::Invalid);
            }
            let first = self
                .nodes
                .get(parent)
                .ok_or(JsonError::Invalid)?
                .first_child;
            if self.key_exists(first, key)? {
                return Err(JsonError::Invalid);
            }
            let child = self.read_value(depth + 1, Some(key))?;
            self.attach(parent, child, &mut last)?;
            if self.eat(b',') {
                continue;
            }
            if !self.eat(b'}') {
                return Err(JsonError::Invalid);
            }
            return Ok(());
        }
    }

    fn read_value(&mut self, depth: usize, key: Option<TextSpan>) -> Result<u32, JsonError> {
        if depth > JSON_DEPTH_LIMIT || self.node_count >= JSON_NODE_LIMIT {
            return Err(JsonError::Invalid);
        }
        let index = self.node_count;
        self.node_count += 1;
        {
            let node = self.nodes.get_mut(index).ok_or(JsonError::NodeCapacity)?;
            *node = JsonNode::empty();
            if let Some(key) = key {
                node.key_offset = key.offset;
                node.key_len = key.len;
            }
        }
        self.space();
        if self.cursor == self.source.len() {
            return Err(JsonError::Invalid);
        }

        if self.source.get(self.cursor).copied() == Some(b'"') {
            let span = self.read_string()?;
            let node = self.nodes.get_mut(index).ok_or(JsonError::Invalid)?;
            node.kind = JsonType::String;
            node.text_offset = span.offset;
            node.text_len = span.len;
            return Ok(index as u32);
        }
        if self.eat(b'{') {
            self.nodes.get_mut(index).ok_or(JsonError::Invalid)?.kind = JsonType::Object;
            self.read_object(index, depth)?;
            return Ok(index as u32);
        }
        if self.eat(b'[') {
            self.nodes.get_mut(index).ok_or(JsonError::Invalid)?.kind = JsonType::Array;
            self.read_array(index, depth)?;
            return Ok(index as u32);
        }

        if let Some(value) = self.read_literal(index, JsonType::Bool, b"true")? {
            return Ok(value);
        }
        if let Some(value) = self.read_literal(index, JsonType::Bool, b"false")? {
            return Ok(value);
        }
        if let Some(value) = self.read_literal(index, JsonType::Null, b"null")? {
            return Ok(value);
        }
        self.read_number(index)
    }
}

/// Safe, allocation-free entry point for Rust callers. The caller owns all
/// storage and must provide enough nodes and text bytes for the document.
pub fn parse_json(
    source: &[u8],
    nodes: &mut [JsonNode],
    text: &mut [u8],
) -> Result<JsonDocument, JsonError> {
    if source.is_empty() || source.len() > JSON_BODY_LIMIT {
        return Err(JsonError::Invalid);
    }
    let mut parser = Parser {
        source,
        nodes,
        text,
        cursor: 0,
        node_count: 0,
        text_len: 0,
    };
    let root = parser.read_value(0, None)?;
    parser.space();
    if parser.cursor != parser.source.len() {
        return Err(JsonError::Invalid);
    }
    if parser.node_count > u32::MAX as usize || parser.text_len > u32::MAX as usize {
        return Err(JsonError::Invalid);
    }
    Ok(JsonDocument {
        root,
        node_count: parser.node_count as u32,
        text_len: parser.text_len as u32,
    })
}

unsafe fn mut_slice<'a, T>(ptr: *mut T, len: usize) -> &'a mut [T] {
    if len == 0 {
        &mut []
    } else {
        unsafe { core::slice::from_raw_parts_mut(ptr, len) }
    }
}

/// Parse one JSON value into caller-owned storage.
///
/// # Safety
/// `source` must be valid for `source_len` bytes. Nonzero-capacity `nodes` and
/// `text` pointers must be valid for their respective capacities, and
/// `document` must be valid for writes. The input, node array, text arena, and
/// document must not overlap. No pointer is retained after this call returns.
#[no_mangle]
pub unsafe extern "C" fn dr_json_parse(
    source: *const u8,
    source_len: usize,
    nodes: *mut JsonNode,
    node_capacity: usize,
    text: *mut u8,
    text_capacity: usize,
    document: *mut JsonDocument,
) -> i32 {
    if document.is_null() {
        return DR_JSON_BAD_ARGUMENT;
    }
    unsafe { *document = JsonDocument::empty() };
    if (source_len != 0 && source.is_null())
        || (node_capacity != 0 && nodes.is_null())
        || (text_capacity != 0 && text.is_null())
    {
        return DR_JSON_BAD_ARGUMENT;
    }
    if source_len == 0 || source_len > JSON_BODY_LIMIT {
        return DR_JSON_INVALID;
    }
    let source = unsafe { core::slice::from_raw_parts(source, source_len) };
    let nodes = unsafe { mut_slice(nodes, node_capacity) };
    let text = unsafe { mut_slice(text, text_capacity) };
    match parse_json(source, nodes, text) {
        Ok(parsed) => {
            unsafe { *document = parsed };
            DR_JSON_OK
        }
        Err(error) => error.status(),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::vec::Vec;

    fn parse(input: &[u8]) -> Result<(JsonDocument, Vec<JsonNode>, Vec<u8>), JsonError> {
        let mut nodes = std::vec![JsonNode::empty(); JSON_NODE_LIMIT];
        let mut text = std::vec![0u8; input.len()];
        match parse_json(input, &mut nodes, &mut text) {
            Ok(document) => Ok((document, nodes, text)),
            Err(error) => Err(error),
        }
    }

    fn valid(input: &[u8]) -> (JsonDocument, Vec<JsonNode>, Vec<u8>) {
        parse(input).unwrap_or_else(|error| panic!("valid input rejected: {:?}", error))
    }

    fn invalid(input: &[u8]) {
        assert!(parse(input).is_err(), "invalid input accepted: {:?}", input);
    }

    fn span_text(text: &[u8], offset: u32, len: u32) -> &[u8] {
        &text[offset as usize..(offset + len) as usize]
    }

    fn nested_arrays(depth: usize) -> Vec<u8> {
        let mut input = std::vec![b'['; depth];
        input.push(b'0');
        input.extend(std::iter::repeat_n(b']', depth));
        input
    }

    fn array_with_values(count: usize) -> Vec<u8> {
        let mut input = std::vec![b'['];
        for i in 0..count {
            if i != 0 {
                input.push(b',');
            }
            input.push(b'0');
        }
        input.push(b']');
        input
    }

    fn object_with_keys(count: usize) -> Vec<u8> {
        let mut input = std::vec![b'{'];
        for i in 0..count {
            if i != 0 {
                input.push(b',');
            }
            let member = std::format!("\"k{}\":0", i);
            input.extend_from_slice(member.as_bytes());
        }
        input.push(b'}');
        input
    }

    fn node_limit_input(extra: usize) -> Vec<u8> {
        // 1 root + 512 arrays + 7679 scalar values = 8192 nodes.
        let mut input = std::vec![b'['];
        for array in 0..512 {
            if array != 0 {
                input.push(b',');
            }
            input.push(b'[');
            let values = if array == 511 { 14 + extra } else { 15 };
            for value in 0..values {
                if value != 0 {
                    input.push(b',');
                }
                input.push(b'0');
            }
            input.push(b']');
        }
        input.push(b']');
        input
    }

    #[test]
    fn dom_copies_scalar_text_and_object_keys() {
        let (document, nodes, text) = valid(b"{\"a\":\"x\\n\\u20ac\",\"b\":[true,null,-2.5e+2]}");
        assert_eq!(document.node_count, 6);
        let root = &nodes[document.root as usize];
        assert_eq!(root.kind, JsonType::Object);
        assert_eq!(root.child_count, 2);

        let a = &nodes[root.first_child as usize];
        assert_eq!(a.kind, JsonType::String);
        assert_eq!(span_text(&text, a.key_offset, a.key_len), b"a");
        assert_eq!(
            span_text(&text, a.text_offset, a.text_len),
            b"x\n\xe2\x82\xac"
        );

        let b = &nodes[a.next_sibling as usize];
        assert_eq!(b.kind, JsonType::Array);
        assert_eq!(span_text(&text, b.key_offset, b.key_len), b"b");
        assert_eq!(b.child_count, 3);
        let boolean = &nodes[b.first_child as usize];
        let null = &nodes[boolean.next_sibling as usize];
        let number = &nodes[null.next_sibling as usize];
        assert_eq!(boolean.key_offset, JSON_NO_KEY);
        assert_eq!(
            span_text(&text, boolean.text_offset, boolean.text_len),
            b"true"
        );
        assert_eq!(span_text(&text, null.text_offset, null.text_len), b"null");
        assert_eq!(
            span_text(&text, number.text_offset, number.text_len),
            b"-2.5e+2"
        );
        assert_eq!(number.next_sibling, JSON_NO_NODE);
    }

    #[test]
    fn strings_decode_escapes_and_validate_utf8() {
        valid(b"\"\\u0041\\u20ac\\ud83d\\ude00\\\"\\\\\\/\\b\\f\\n\\r\\t\"");
        valid(b"\"\xc2\x80\xe0\xa0\x80\xf0\x90\x80\x80\"");
        valid(b"\"\xef\xbf\xbe\""); // Noncharacters are valid UTF-8.
        invalid(b"\"\x01\"");
        invalid(b"\"\n\"");
        invalid(b"\"\\x20\"");
        invalid(b"\"\\u12x4\"");
        invalid(b"\"\\ud800\"");
        invalid(b"\"\\ud800\\u0041\"");
        invalid(b"\"\\udc00\"");
        invalid(b"\"\x80\"");
        invalid(b"\"\xc0\x80\"");
        invalid(b"\"\xe0\x80\x80\"");
        invalid(b"\"\xf0\x80\x80\x80\"");
        invalid(b"\"\xed\xa0\x80\"");
        invalid(b"\"\xf4\x90\x80\x80\"");
        invalid(b"\"\xe2\x82\"");
        invalid(b"\"\xe2\x28\xa1\"");
    }

    #[test]
    fn string_limit_is_decoded_bytes() {
        let mut exact = std::vec![b'"'];
        exact.extend(std::iter::repeat_n(b'a', JSON_STRING_LIMIT));
        exact.push(b'"');
        valid(&exact);
        let mut too_long = exact.clone();
        too_long.insert(1, b'a');
        invalid(&too_long);

        let mut escaped = std::vec![b'"'];
        for _ in 0..JSON_STRING_LIMIT {
            escaped.extend_from_slice(b"\\n");
        }
        escaped.push(b'"');
        valid(&escaped);
        escaped.insert(1, b'\\');
        escaped.insert(2, b'n');
        invalid(&escaped);
    }

    #[test]
    fn numbers_follow_the_reader_grammar() {
        for number in [
            &b"0"[..],
            &b"-0"[..],
            &b"1"[..],
            &b"-12.34"[..],
            &b"0.0"[..],
            &b"1e0"[..],
            &b"1E+2"[..],
            &b"1e-2"[..],
            &b"1e999999"[..],
        ] {
            let (document, nodes, text) = valid(number);
            let root = &nodes[document.root as usize];
            assert_eq!(root.kind, JsonType::Number);
            assert_eq!(span_text(&text, root.text_offset, root.text_len), number);
        }
        for number in [
            &b""[..],
            &b"+1"[..],
            &b".1"[..],
            &b"01"[..],
            &b"-01"[..],
            &b"-"[..],
            &b"1."[..],
            &b"1e"[..],
            &b"1e+"[..],
            &b"--1"[..],
            &b"NaN"[..],
            &b"Infinity"[..],
            &b"truex"[..],
        ] {
            invalid(number);
        }
        let mut exact = std::vec![b'1'];
        exact.extend(std::iter::repeat_n(b'0', JSON_NUMBER_LIMIT - 1));
        valid(&exact);
        exact.push(b'0');
        invalid(&exact);
    }

    #[test]
    fn whitespace_containers_and_duplicate_keys_match() {
        valid(b" \t\r\n { \"a\" : [ 1 , true , null ] , \"empty\" : { } } \n");
        invalid(b"\x0b0");
        invalid(b"[1,]");
        invalid(b"{\"a\":1,}");
        invalid(b"[1 2]");
        invalid(b"{\"a\" 1}");
        invalid(b"{\"a\":1,\"a\":2}");
        invalid(b"{\"a\":1,\"\\u0061\":2}");
        invalid(b"{\"\":1,\"\":2}");
        valid(b"{\"\":1}");
    }

    #[test]
    fn container_depth_and_limits_are_enforced() {
        valid(&nested_arrays(8));
        invalid(&nested_arrays(9));
        valid(&array_with_values(JSON_ARRAY_LIMIT));
        invalid(&array_with_values(JSON_ARRAY_LIMIT + 1));
        valid(&object_with_keys(JSON_OBJECT_LIMIT));
        invalid(&object_with_keys(JSON_OBJECT_LIMIT + 1));
    }

    #[test]
    fn value_node_limit_does_not_count_keys() {
        valid(&node_limit_input(0));
        invalid(&node_limit_input(1));

        // Each key has its own decoded text span, but only its value is a node.
        let (document, nodes, _) = valid(b"{\"a\":0,\"b\":0}");
        assert_eq!(document.node_count, 3);
        let root = &nodes[document.root as usize];
        assert_eq!(root.child_count, 2);
        assert_ne!(nodes[root.first_child as usize].key_offset, JSON_NO_KEY);
    }

    #[test]
    fn body_limit_and_ffi_status_are_checked() {
        let mut exact = std::vec![b'0'];
        exact.extend(std::iter::repeat_n(b' ', JSON_BODY_LIMIT - 1));
        valid(&exact);
        exact.push(b' ');
        invalid(&exact);
        invalid(b"");

        let input = b"{\"x\":1}";
        let mut nodes = std::vec![JsonNode::empty(); 8];
        let mut text = std::vec![0u8; input.len()];
        let mut document = JsonDocument::empty();
        let status = unsafe {
            dr_json_parse(
                input.as_ptr(),
                input.len(),
                nodes.as_mut_ptr(),
                nodes.len(),
                text.as_mut_ptr(),
                text.len(),
                &mut document,
            )
        };
        assert_eq!(status, DR_JSON_OK);
        assert_eq!(document.node_count, 2);
        assert_eq!(document.root, 0);
    }
}
