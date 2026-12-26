//! Port of Source/move_layout.h and Source/move_projection.h: panel geometry
//! (fit/clamp/resolve/store), layout settings stream load/write and the move
//! projection matrix. No allocation; settings text is parsed from and written
//! to caller buffers. `std::min`/`std::max`/`std::clamp`/`std::round` semantics
//! are reproduced exactly without std, and floats are formatted exactly like
//! `printf("%.*g", 9, value)` (the default ostream format with
//! `setprecision(9)`), using exact integer arithmetic.

#[repr(u32)]
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
#[allow(dead_code)] // Panel numbers are shared with the native UI.
pub enum MovePanel {
    Player = 0,
    Party = 1,
    Target = 2,
    Chat = 3,
    Minimap = 4,
    Buffs = 5,
    Count = 6,
}

pub const MOVE_PANEL_COUNT: u32 = MovePanel::Count as u32;

#[repr(C)]
#[derive(Clone, Copy, Default, PartialEq, Debug)]
pub struct MoveRect {
    pub x: f32,
    pub y: f32,
    pub width: f32,
    pub height: f32,
}

impl MoveRect {
    pub fn valid(&self) -> bool {
        self.x.is_finite()
            && self.y.is_finite()
            && self.width.is_finite()
            && self.height.is_finite()
            && self.x.abs() <= 32768.0
            && self.y.abs() <= 32768.0
            && self.width > 0.0
            && self.height > 0.0
            && self.width <= 16384.0
            && self.height <= 16384.0
    }
}

#[no_mangle]
pub extern "C" fn dr_move_rect_valid(rect: &MoveRect) -> bool {
    rect.valid()
}

#[no_mangle]
pub extern "C" fn dr_move_resizable(panel: u32) -> bool {
    panel < MOVE_PANEL_COUNT
}

#[no_mangle]
pub extern "C" fn dr_move_fixed_aspect(panel: u32) -> bool {
    panel < MovePanel::Chat as u32 || panel == MovePanel::Buffs as u32
}

// std::min/std::max compare with `<`, so a NaN first argument is returned
// unchanged; f32::min/f32::max would instead discard NaN.
fn cpp_min(a: f32, b: f32) -> f32 {
    if b < a {
        b
    } else {
        a
    }
}

fn cpp_max(a: f32, b: f32) -> f32 {
    if a < b {
        b
    } else {
        a
    }
}

// std::clamp without the panic-on-invalid-bounds assert: (v < lo) ? lo :
// (hi < v) ? hi : v, which matches C++ for every input, NaN included.
fn cpp_clamp_f32(v: f32, lo: f32, hi: f32) -> f32 {
    if v < lo {
        lo
    } else if hi < v {
        hi
    } else {
        v
    }
}

// std::round (half away from zero) without std: float-to-int casts truncate
// toward zero and saturate.
fn round_away_f32(x: f32) -> f32 {
    if !x.is_finite() || x.abs() >= 16777216.0 {
        return x; // NaN/inf pass through; at 2^24 there are no fractional bits
    }
    let t = x as i64;
    let frac = x - t as f32;
    if frac >= 0.5 {
        (t + 1) as f32
    } else if frac <= -0.5 {
        (t - 1) as f32
    } else if t == 0 && x.is_sign_negative() {
        -0.0
    } else {
        t as f32
    }
}

#[no_mangle]
pub extern "C" fn dr_fit_move_aspect(
    panel: u32,
    mut rect: MoveRect,
    native: &MoveRect,
    width: f32,
    height: f32,
    out: &mut MoveRect,
) {
    if !dr_move_fixed_aspect(panel) || !rect.valid() || !native.valid() {
        *out = rect;
        return;
    }
    // std::min({...}) evaluates as a left-to-right min_element chain.
    let maximum = cpp_min(
        cpp_min(
            cpp_min(640.0 / native.width, 640.0 / native.height),
            width / native.width,
        ),
        height / native.height,
    );
    let minimum = cpp_min(maximum, cpp_max(80.0 / native.width, 20.0 / native.height));
    // Every bound here is finite and ordered, so the clamp matches std::clamp.
    let scale = cpp_clamp_f32(rect.width / native.width, minimum, maximum);
    rect.width = round_away_f32(native.width * scale);
    rect.height = round_away_f32(native.height * scale);
    *out = rect;
}

#[repr(C)]
#[derive(Clone, Copy, Default, PartialEq, Debug)]
pub struct MovePlacement {
    pub custom: bool,
    pub x: f32,
    pub y: f32,
    pub width: f32,
    pub height: f32,
}

impl MovePlacement {
    pub fn valid(&self) -> bool {
        self.x.is_finite()
            && self.y.is_finite()
            && self.width.is_finite()
            && self.height.is_finite()
            && self.x >= 0.0
            && self.x <= 1.0
            && self.y >= 0.0
            && self.y <= 1.0
            && self.width >= 0.0
            && self.height >= 0.0
            && self.width <= 16384.0
            && self.height <= 16384.0
    }
}

#[no_mangle]
pub extern "C" fn dr_move_placement_valid(placement: &MovePlacement) -> bool {
    placement.valid()
}

#[repr(C)]
#[derive(Clone, Copy, PartialEq, Debug)]
pub struct MoveLayoutSettings {
    pub enabled: bool,
    pub panels: [MovePlacement; MOVE_PANEL_COUNT as usize],
}

// Matches the C++ default member initializers (enabled = true).
impl Default for MoveLayoutSettings {
    fn default() -> Self {
        Self {
            enabled: true,
            panels: [MovePlacement::default(); MOVE_PANEL_COUNT as usize],
        }
    }
}

#[no_mangle]
pub extern "C" fn dr_clamp_move_rect(
    panel: u32,
    mut rect: MoveRect,
    width: f32,
    height: f32,
    out: &mut MoveRect,
) {
    if panel >= MOVE_PANEL_COUNT
        || !rect.valid()
        || !width.is_finite()
        || !height.is_finite()
        || width < 320.0
        || height < 200.0
        || width > 16384.0
        || height > 16384.0
    {
        *out = MoveRect::default();
        return;
    }
    if panel == MovePanel::Minimap as u32 {
        let v = cpp_clamp_f32(
            cpp_min(rect.width, rect.height),
            120.0,
            cpp_min(cpp_min(400.0, width), height),
        );
        rect.width = v;
        rect.height = v;
    } else if panel == MovePanel::Chat as u32 {
        rect.width = cpp_clamp_f32(rect.width, 240.0, width);
        rect.height = cpp_clamp_f32(rect.height, 120.0, height);
    } else {
        rect.width = cpp_clamp_f32(rect.width, 80.0, cpp_min(640.0, width));
        rect.height = cpp_clamp_f32(rect.height, 20.0, cpp_min(640.0, height));
    }
    // Every bound here is finite and ordered.
    rect.x = cpp_clamp_f32(rect.x, 0.0, cpp_max(0.0, width - rect.width));
    rect.y = cpp_clamp_f32(rect.y, 0.0, cpp_max(0.0, height - rect.height));
    *out = rect;
}

#[no_mangle]
pub extern "C" fn dr_resolve_move_rect(
    panel: u32,
    placement: &MovePlacement,
    mut native: MoveRect,
    width: f32,
    height: f32,
    out: &mut MoveRect,
) {
    if !placement.custom || !placement.valid() {
        *out = native;
        return;
    }
    let original = native;
    if dr_move_resizable(panel) && placement.width > 0.0 && placement.height > 0.0 {
        native.width = placement.width;
        native.height = placement.height;
    }
    dr_fit_move_aspect(panel, native, &original, width, height, &mut native);
    native.x = placement.x * cpp_max(0.0, width - native.width);
    native.y = placement.y * cpp_max(0.0, height - native.height);
    dr_clamp_move_rect(panel, native, width, height, out);
}

#[no_mangle]
pub extern "C" fn dr_store_move_rect(
    panel: u32,
    rect: MoveRect,
    width: f32,
    height: f32,
    out: &mut MovePlacement,
) {
    let mut clamped = rect;
    dr_clamp_move_rect(panel, rect, width, height, &mut clamped);
    if !clamped.valid() {
        *out = MovePlacement::default();
        return;
    }
    *out = MovePlacement {
        custom: true,
        x: if width > clamped.width {
            clamped.x / (width - clamped.width)
        } else {
            0.0
        },
        y: if height > clamped.height {
            clamped.y / (height - clamped.height)
        } else {
            0.0
        },
        width: if dr_move_resizable(panel) {
            clamped.width
        } else {
            0.0
        },
        height: if dr_move_resizable(panel) {
            clamped.height
        } else {
            0.0
        },
    };
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct MoveProjection {
    pub sx: f32,
    pub sy: f32,
    pub tx: f32,
    pub ty: f32,
}

#[no_mangle]
pub extern "C" fn dr_move_projection_around(
    x: f32,
    y: f32,
    sx: f32,
    sy: f32,
    width: f32,
    height: f32,
    out: &mut MoveProjection,
) {
    *out = MoveProjection {
        sx,
        sy,
        tx: (sx - 1.0) * (1.0 - 2.0 * x / width),
        ty: (1.0 - sy) * (1.0 - 2.0 * y / height),
    };
}

#[no_mangle]
pub extern "C" fn dr_move_projection_apply(
    projection: &MoveProjection,
    matrix: &[f32; 16],
    out: &mut [f32; 16],
) {
    *out = *matrix;
    for row in 0..4usize {
        // row < 4, so row*4+3 <= 15: every access below stays in bounds.
        unsafe {
            let m = matrix.as_ptr();
            let r = out.as_mut_ptr();
            *r.add(row * 4) = *m.add(row * 4) * projection.sx + *m.add(row * 4 + 3) * projection.tx;
            *r.add(row * 4 + 1) =
                *m.add(row * 4 + 1) * projection.sy + *m.add(row * 4 + 3) * projection.ty;
        }
    }
}

// ---------------------------------------------------------------------------
// MoveLayoutSettings::Load / Write over caller buffers.
// ---------------------------------------------------------------------------

// Cursor over a caller buffer. Every write goes through checked slice access
// so the object needs no panic runtime; writes past the end are dropped (the
// buffers here are always sized for the full output).
struct Writer<'a> {
    buf: &'a mut [u8],
    pos: usize,
}

impl<'a> Writer<'a> {
    fn new(buf: &'a mut [u8]) -> Self {
        Self { buf, pos: 0 }
    }

    fn push(&mut self, byte: u8) {
        if let Some(slot) = self.buf.get_mut(self.pos) {
            *slot = byte;
        }
        self.pos += 1;
    }

    fn len(&self) -> usize {
        self.pos
    }
}

fn write_u32(w: &mut Writer, mut value: u32) {
    let mut digits = [0u8; 10];
    let mut n = 0;
    while let Some(slot) = digits.get_mut(n) {
        *slot = b'0' + (value % 10) as u8;
        n += 1;
        value /= 10;
        if value == 0 {
            break;
        }
    }
    while n > 0 {
        n -= 1;
        if let Some(&digit) = digits.get(n) {
            w.push(digit);
        }
    }
}

// 256-bit unsigned integer (little-endian limbs) used for exact decimal
// scaling in the %g formatter.
#[derive(Clone, Copy)]
struct U256([u64; 4]);

impl U256 {
    fn from_u64(v: u64) -> Self {
        U256([v, 0, 0, 0])
    }

    fn mul_small(&mut self, m: u32) {
        let mut carry = 0u128;
        for limb in self.0.iter_mut() {
            let v = *limb as u128 * m as u128 + carry;
            *limb = v as u64;
            carry = v >> 64;
        }
        // A carry past 256 bits is unreachable for the inputs used here.
    }

    fn shl_small(&mut self, bits: usize) {
        if bits == 0 || bits >= 64 {
            return; // bits >= 64 is unreachable for the inputs used here
        }
        let mut carry = 0u64;
        for limb in self.0.iter_mut() {
            let v = *limb;
            *limb = (v << bits) | carry;
            carry = v >> (64 - bits);
        }
        // A carry past 256 bits is unreachable for the inputs used here.
    }

    // Low 64 bits of (self >> bits).
    fn shr_low(&self, bits: usize) -> u64 {
        let word = bits / 64;
        let rem = bits % 64;
        let lo = self.0.get(word).copied().unwrap_or(0);
        if rem == 0 {
            return lo;
        }
        let hi = self.0.get(word + 1).copied().unwrap_or(0);
        (lo >> rem) | (hi << (64 - rem))
    }

    fn bit(&self, i: usize) -> bool {
        if i >= 256 {
            return false;
        }
        let Some(&limb) = self.0.get(i / 64) else {
            return false;
        };
        (limb >> (i % 64)) & 1 == 1
    }

    // Whether any bit below position i is set.
    fn any_below(&self, i: usize) -> bool {
        if i == 0 {
            return false;
        }
        if i >= 256 {
            return self.0.iter().any(|&l| l != 0);
        }
        let word = i / 64;
        let rem = i % 64;
        if let Some(head) = self.0.get(..word) {
            if head.iter().any(|&l| l != 0) {
                return true;
            }
        }
        rem != 0
            && self
                .0
                .get(word)
                .is_some_and(|&limb| (limb & ((1u64 << rem) - 1)) != 0)
    }
}

// round_half_even(d * 10^k) for d = m * 2^e with m odd, computed with exact
// integer arithmetic. The result is below 2^63 for every exponent guess the
// formatter produces.
fn scaled_significand(m: u64, e: i32, k: i32) -> u64 {
    if k >= 0 {
        // d * 10^k = m * 5^k * 2^(e+k)
        let mut a = U256::from_u64(m);
        for _ in 0..k {
            a.mul_small(5);
        }
        let j = e + k;
        if j >= 0 {
            // The product is an integer.
            a.shl_small(j as usize);
            a.shr_low(0)
        } else {
            // Divide by 2^-j with round-half-to-even.
            let shift = (-j) as usize;
            let half = a.bit(shift - 1);
            let rest = a.any_below(shift - 1);
            let mut q = a.shr_low(shift);
            if half && (rest || q & 1 == 1) {
                q += 1;
            }
            q
        }
    } else {
        // d * 10^k = m * 2^(e+k) / 5^-k
        let mut den: u128 = 1;
        for _ in 0..(-k) {
            den *= 5;
        }
        let num_shift = e + k;
        let (num, den) = if num_shift >= 0 {
            let Some(num) = (m as u128).checked_shl(num_shift as u32) else {
                return 0; // unreachable for valid exponent guesses
            };
            (num, den)
        } else {
            // Only reachable for far-off exponent guesses; the quotient is
            // then tiny. Beyond this shift the denominator exceeds 2*m.
            if (-num_shift) > 53 {
                return 0;
            }
            let Some(den) = den.checked_shl((-num_shift) as u32) else {
                return 0;
            };
            (m as u128, den)
        };
        // den is a power of five, never zero; checked ops keep the object
        // free of panic references.
        let (Some(q), Some(r)) = (num.checked_div(den), num.checked_rem(den)) else {
            return 0;
        };
        let twice = r * 2;
        (if twice > den || (twice == den && q & 1 == 1) {
            q + 1
        } else {
            q
        }) as u64
    }
}

const POW10: [f64; 23] = [
    1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16,
    1e17, 1e18, 1e19, 1e20, 1e21, 1e22,
];

// Formats a finite f32 exactly like printf("%.*g", 9, (double)value) into `w`.
fn format_g9_into(w: &mut Writer, value: f32) {
    if value == 0.0 {
        if value.is_sign_negative() {
            w.push(b'-');
        }
        w.push(b'0');
    } else {
        let negative = value.is_sign_negative();
        let d = (value as f64).abs();
        // Decompose d = m * 2^e with m odd.
        let bits = d.to_bits();
        let exp_field = ((bits >> 52) & 0x7ff) as i32;
        let frac = bits & 0x000f_ffff_ffff_ffff;
        let (mut m, mut e) = if exp_field == 0 {
            (frac, -1074)
        } else {
            (frac | (1u64 << 52), exp_field - 1075)
        };
        while m & 1 == 0 {
            m >>= 1;
            e += 1;
        }
        // Estimate the decimal exponent (off by at most one).
        let mut y = d;
        let mut x = 0i32;
        while y >= 10.0 {
            y /= 10.0;
            x += 1;
        }
        while y < 1.0 {
            y *= 10.0;
            x -= 1;
        }
        // Exact 9-digit significand, correcting the estimate.
        let mut s = 0u64;
        for _ in 0..16 {
            s = scaled_significand(m, e, 8 - x);
            if s >= 1_000_000_000 {
                x += 1;
                continue;
            }
            if s < 100_000_000 {
                x -= 1;
                continue;
            }
            break;
        }
        let mut digits = [0u8; 9];
        let mut v = s;
        for i in (0..9).rev() {
            if let Some(slot) = digits.get_mut(i) {
                *slot = b'0' + (v % 10) as u8;
            }
            v /= 10;
        }
        if negative {
            w.push(b'-');
        }
        if !(-4..9).contains(&x) {
            // Scientific: d[.ddd]e±XX with trailing zeros stripped.
            if let Some(&first) = digits.first() {
                w.push(first);
            }
            let mut last = 9;
            while last > 1 && digits.get(last - 1).copied() == Some(b'0') {
                last -= 1;
            }
            if last > 1 {
                w.push(b'.');
                for digit in digits.iter().take(last).skip(1) {
                    w.push(*digit);
                }
            }
            w.push(b'e');
            w.push(if x < 0 { b'-' } else { b'+' });
            let magnitude = x.unsigned_abs();
            if magnitude < 10 {
                w.push(b'0');
            }
            write_u32(w, magnitude);
        } else if x >= 0 {
            // Fixed: integer part digits[0..=x], fraction stripped.
            for digit in digits.iter().take(x as usize + 1) {
                w.push(*digit);
            }
            let mut last = 9;
            while last > x as usize + 1 && digits.get(last - 1).copied() == Some(b'0') {
                last -= 1;
            }
            if last > x as usize + 1 {
                w.push(b'.');
                for digit in digits.iter().take(last).skip(x as usize + 1) {
                    w.push(*digit);
                }
            }
        } else {
            // -4 <= x < 0: 0.00...digits with trailing zeros stripped.
            w.push(b'0');
            w.push(b'.');
            for _ in 0..(-x - 1) {
                w.push(b'0');
            }
            let mut last = 9;
            while last > 1 && digits.get(last - 1).copied() == Some(b'0') {
                last -= 1;
            }
            for digit in digits.iter().take(last) {
                w.push(*digit);
            }
        }
    }
}

// Formats a finite f32 exactly like printf("%.*g", 9, (double)value) and
// returns the number of bytes written to `out`.
#[cfg(test)]
fn format_g9(value: f32, out: &mut [u8]) -> usize {
    let mut w = Writer::new(out);
    format_g9_into(&mut w, value);
    w.len()
}

fn layout_write(settings: &MoveLayoutSettings, out: &mut [u8]) -> usize {
    for panel in &settings.panels {
        if !panel.valid() {
            return 0;
        }
    }
    let mut w = Writer::new(out);
    w.push(b'2');
    w.push(b' ');
    w.push(if settings.enabled { b'1' } else { b'0' });
    w.push(b'\n');
    for panel in &settings.panels {
        w.push(if panel.custom { b'1' } else { b'0' });
        w.push(b' ');
        format_g9_into(&mut w, panel.x);
        w.push(b' ');
        format_g9_into(&mut w, panel.y);
        w.push(b' ');
        format_g9_into(&mut w, panel.width);
        w.push(b' ');
        format_g9_into(&mut w, panel.height);
        w.push(b'\n');
    }
    w.len()
}

/// Serializes `settings` exactly like MoveLayoutSettings::Write and returns
/// the number of bytes written. Returns 0 when a panel is invalid, when `out`
/// is too small, or when `out` is null while a nonempty serialization is
/// required; in those cases nothing is written.
#[no_mangle]
pub unsafe extern "C" fn dr_layout_write(
    settings: &MoveLayoutSettings,
    out: *mut u8,
    capacity: usize,
) -> usize {
    let mut buf = [0u8; 600];
    let len = layout_write(settings, &mut buf);
    if len == 0 || capacity < len || out.is_null() {
        return 0;
    }
    unsafe { core::ptr::copy_nonoverlapping(buf.as_ptr(), out, len) };
    len
}

struct Parser<'a> {
    bytes: &'a [u8],
    pos: usize,
}

impl<'a> Parser<'a> {
    fn skip_ws(&mut self) {
        while let Some(&b) = self.bytes.get(self.pos) {
            if matches!(b, b' ' | b'\t' | b'\n' | 0x0b | 0x0c | b'\r') {
                self.pos += 1;
            } else {
                break;
            }
        }
    }

    // operator>> for unsigned: optional sign, decimal digits; a negative
    // nonzero value is out of range (failbit), "-0" is zero.
    fn parse_u32(&mut self) -> Option<u32> {
        self.skip_ws();
        let mut negative = false;
        match self.bytes.get(self.pos) {
            Some(b'+') => self.pos += 1,
            Some(b'-') => {
                negative = true;
                self.pos += 1;
            }
            _ => {}
        }
        let mut value: u32 = 0;
        let mut any = false;
        while let Some(&b) = self.bytes.get(self.pos) {
            if !b.is_ascii_digit() {
                break;
            }
            any = true;
            value = value.checked_mul(10)?.checked_add((b - b'0') as u32)?;
            self.pos += 1;
        }
        if !any || (negative && value != 0) {
            return None;
        }
        Some(value)
    }

    // operator>> for float: decimal floating point as strtod parses it. Hex
    // floats and ERANGE edge cases are not reproduced (see module notes).
    fn parse_f32(&mut self) -> Option<f32> {
        self.skip_ws();
        let start = self.pos;
        let mut negative = false;
        match self.bytes.get(self.pos) {
            Some(b'+') => self.pos += 1,
            Some(b'-') => {
                negative = true;
                self.pos += 1;
            }
            _ => {}
        }
        let mut mantissa = 0f64;
        let mut any = false;
        let mut nonzero = false;
        let mut frac_digits = 0i32;
        while let Some(&b) = self.bytes.get(self.pos) {
            if !b.is_ascii_digit() {
                break;
            }
            any = true;
            nonzero = nonzero || b != b'0';
            mantissa = mantissa * 10.0 + (b - b'0') as f64;
            self.pos += 1;
        }
        if self.bytes.get(self.pos) == Some(&b'.') {
            self.pos += 1;
            while let Some(&b) = self.bytes.get(self.pos) {
                if !b.is_ascii_digit() {
                    break;
                }
                any = true;
                nonzero = nonzero || b != b'0';
                mantissa = mantissa * 10.0 + (b - b'0') as f64;
                frac_digits += 1;
                self.pos += 1;
            }
        }
        if !any {
            self.pos = start;
            return None;
        }
        let mut exp10 = -frac_digits;
        if matches!(self.bytes.get(self.pos), Some(b'e') | Some(b'E')) {
            let save = self.pos;
            self.pos += 1;
            let mut exp_negative = false;
            match self.bytes.get(self.pos) {
                Some(b'+') => self.pos += 1,
                Some(b'-') => {
                    exp_negative = true;
                    self.pos += 1;
                }
                _ => {}
            }
            let mut exp_value: i32 = 0;
            let mut exp_any = false;
            while let Some(&b) = self.bytes.get(self.pos) {
                if !b.is_ascii_digit() {
                    break;
                }
                exp_any = true;
                exp_value = (exp_value * 10 + (b - b'0') as i32).min(100_000);
                self.pos += 1;
            }
            if exp_any {
                exp10 += if exp_negative { -exp_value } else { exp_value };
            } else {
                self.pos = save; // an 'e' without exponent digits is not consumed
            }
        }
        let mut value = mantissa;
        let mut e = exp10;
        while e >= 22 {
            value *= 1e22;
            e -= 22;
        }
        if e > 0 {
            let &power = POW10.get(e as usize)?;
            value *= power;
        }
        while e <= -22 {
            value /= 1e22;
            e += 22;
        }
        if e < 0 {
            let &power = POW10.get((-e) as usize)?;
            value /= power;
        }
        if negative {
            value = -value;
        }
        if !value.is_finite() {
            return None; // overflow: failbit
        }
        let result = value as f32;
        if result.is_infinite() {
            return None; // float overflow: failbit
        }
        if nonzero && (result == 0.0 || result.abs() < f32::MIN_POSITIVE) {
            return None; // float underflow: failbit
        }
        Some(result)
    }
}

fn layout_load(settings: &mut MoveLayoutSettings, input: &[u8]) -> bool {
    let mut parser = Parser {
        bytes: input,
        pos: 0,
    };
    let mut value = MoveLayoutSettings::default();
    let (Some(version), Some(on)) = (parser.parse_u32(), parser.parse_u32()) else {
        return false;
    };
    if (version != 1 && version != 2) || on > 1 {
        return false;
    }
    value.enabled = on != 0;
    let count = if version == 1 {
        MovePanel::Buffs as usize
    } else {
        MOVE_PANEL_COUNT as usize
    };
    for slot in value.panels.iter_mut().take(count) {
        let (Some(custom), Some(x), Some(y), Some(width), Some(height)) = (
            parser.parse_u32(),
            parser.parse_f32(),
            parser.parse_f32(),
            parser.parse_f32(),
            parser.parse_f32(),
        ) else {
            return false;
        };
        if custom > 1 {
            return false;
        }
        let panel = MovePlacement {
            custom: custom != 0,
            x,
            y,
            width,
            height,
        };
        if !panel.valid() {
            return false;
        }
        *slot = panel;
    }
    parser.skip_ws();
    if parser.pos != input.len() {
        return false;
    }
    *settings = value;
    true
}

/// Parses MoveLayoutSettings::Load from `input` and returns whether it
/// succeeded. On failure `settings` is left unchanged. A null `input` is
/// rejected whenever `len` is nonzero.
#[no_mangle]
pub unsafe extern "C" fn dr_layout_load(
    settings: &mut MoveLayoutSettings,
    input: *const u8,
    len: usize,
) -> bool {
    if len > 0 && input.is_null() {
        return false;
    }
    let bytes = if len == 0 {
        &[]
    } else {
        unsafe { core::slice::from_raw_parts(input, len) }
    };
    layout_load(settings, bytes)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn rect(x: f32, y: f32, w: f32, h: f32) -> MoveRect {
        MoveRect {
            x,
            y,
            width: w,
            height: h,
        }
    }

    #[test]
    fn layout_sizes_match_cpp() {
        assert_eq!(core::mem::size_of::<MoveRect>(), 16);
        assert_eq!(core::mem::size_of::<MovePlacement>(), 20);
        assert_eq!(core::mem::size_of::<MoveProjection>(), 16);
        assert_eq!(
            core::mem::size_of::<MoveLayoutSettings>(),
            1 + 3 + 6 * 20 // bool + padding, then panels
        );
    }

    #[test]
    fn panel_predicates() {
        for panel in 0..6 {
            assert!(dr_move_resizable(panel));
        }
        assert!(!dr_move_resizable(6));
        assert!(!dr_move_resizable(u32::MAX));
        assert!(dr_move_fixed_aspect(0));
        assert!(dr_move_fixed_aspect(1));
        assert!(dr_move_fixed_aspect(2));
        assert!(!dr_move_fixed_aspect(3));
        assert!(!dr_move_fixed_aspect(4));
        assert!(dr_move_fixed_aspect(5));
        assert!(!dr_move_fixed_aspect(6));
    }

    #[test]
    fn validity_exports_and_null_buffers() {
        assert!(dr_move_rect_valid(&rect(0.0, 0.0, 100.0, 100.0)));
        assert!(!dr_move_rect_valid(&rect(0.0, 0.0, 0.0, 100.0)));
        assert!(dr_move_placement_valid(&MovePlacement {
            custom: true,
            x: 0.5,
            y: 0.5,
            width: 320.0,
            height: 200.0,
        }));
        assert!(!dr_move_placement_valid(&MovePlacement {
            custom: false,
            x: 1.5,
            y: 0.0,
            width: 1.0,
            height: 1.0,
        }));
        let settings = MoveLayoutSettings::default();
        let mut out = [0u8; 600];
        // Valid input behaves as before.
        let len = unsafe { dr_layout_write(&settings, out.as_mut_ptr(), 600) };
        assert!(len > 0);
        // Null output is rejected when a serialization is required.
        assert_eq!(
            unsafe { dr_layout_write(&settings, core::ptr::null_mut(), 600) },
            0
        );
        let mut load_settings = MoveLayoutSettings::default();
        let text = "2 1\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n";
        assert!(unsafe { dr_layout_load(&mut load_settings, text.as_ptr(), text.len()) });
        // Null input with nonzero length is rejected; empty input stays invalid.
        assert!(!unsafe { dr_layout_load(&mut load_settings, core::ptr::null(), 8) });
        assert!(!unsafe { dr_layout_load(&mut load_settings, core::ptr::null(), 0) });
    }

    #[test]
    fn rect_validation() {
        assert!(rect(0.0, 0.0, 100.0, 100.0).valid());
        assert!(!rect(0.0, 0.0, 0.0, 100.0).valid());
        assert!(!rect(-32769.0, 0.0, 100.0, 100.0).valid());
        assert!(!rect(0.0, 0.0, 16385.0, 100.0).valid());
        assert!(!rect(f32::NAN, 0.0, 100.0, 100.0).valid());
        assert!(rect(-32768.0, 32768.0, 16384.0, 16384.0).valid());
        let placement = MovePlacement {
            custom: true,
            x: 0.0,
            y: 1.0,
            width: 16384.0,
            height: 0.0,
        };
        assert!(placement.valid());
        assert!(!MovePlacement {
            custom: false,
            x: -0.1,
            y: 0.0,
            width: 1.0,
            height: 1.0
        }
        .valid());
        assert!(!MovePlacement {
            custom: false,
            x: 0.0,
            y: 0.0,
            width: f32::INFINITY,
            height: 1.0
        }
        .valid());
    }

    #[test]
    fn round_away_matches_std() {
        assert_eq!(round_away_f32(2.5), 3.0);
        assert_eq!(round_away_f32(-2.5), -3.0);
        assert_eq!(round_away_f32(0.5), 1.0);
        assert_eq!(round_away_f32(-0.5), -1.0);
        assert_eq!(round_away_f32(0.4999).to_bits(), 0.0f32.to_bits());
        assert_eq!(round_away_f32(-0.4999).to_bits(), (-0.0f32).to_bits());
        assert_eq!(round_away_f32(-0.0).to_bits(), (-0.0f32).to_bits());
        assert!(round_away_f32(f32::NAN).is_nan());
        let mut state = 0x2545_f491u32;
        for _ in 0..100_000 {
            state = state.wrapping_mul(1664525).wrapping_add(1013904223);
            let x = f32::from_bits(state);
            if !x.is_finite() {
                continue;
            }
            assert_eq!(round_away_f32(x).to_bits(), x.round().to_bits(), "x={x}");
        }
    }

    #[test]
    fn fit_aspect() {
        let native = rect(0.0, 0.0, 200.0, 100.0);
        let mut out = MoveRect::default();
        // scale clamped into [0.4, 3.2]: 100/200 = 0.5 stays.
        dr_fit_move_aspect(
            0,
            rect(0.0, 0.0, 100.0, 50.0),
            &native,
            1920.0,
            1080.0,
            &mut out,
        );
        assert_eq!(out, rect(0.0, 0.0, 100.0, 50.0));
        // scale 2: 400x200.
        dr_fit_move_aspect(
            0,
            rect(0.0, 0.0, 400.0, 50.0),
            &native,
            1920.0,
            1080.0,
            &mut out,
        );
        assert_eq!(out, rect(0.0, 0.0, 400.0, 200.0));
        // scale clamped to maximum 3.2: 640/200 = 3.2 -> 640x320.
        dr_fit_move_aspect(
            0,
            rect(0.0, 0.0, 1000.0, 50.0),
            &native,
            1920.0,
            1080.0,
            &mut out,
        );
        assert_eq!(out, rect(0.0, 0.0, 640.0, 320.0));
        // Non-fixed-aspect panels pass through.
        let input = rect(1.0, 2.0, 3.0, 4.0);
        dr_fit_move_aspect(3, input, &native, 1920.0, 1080.0, &mut out);
        assert_eq!(out, input);
        // Invalid rectangles pass through.
        dr_fit_move_aspect(
            0,
            rect(0.0, 0.0, 0.0, 50.0),
            &native,
            1920.0,
            1080.0,
            &mut out,
        );
        assert_eq!(out, rect(0.0, 0.0, 0.0, 50.0));
    }

    #[test]
    fn clamp_rect() {
        let mut out = MoveRect::default();
        // Minimap is forced square.
        dr_clamp_move_rect(4, rect(0.0, 0.0, 300.0, 100.0), 1920.0, 1080.0, &mut out);
        assert_eq!(out, rect(0.0, 0.0, 120.0, 120.0));
        // Chat clamps width/height independently.
        dr_clamp_move_rect(3, rect(10.0, 20.0, 100.0, 50.0), 1920.0, 1080.0, &mut out);
        assert_eq!(out, rect(10.0, 20.0, 240.0, 120.0));
        // Default panels clamp to 80..640 and 20..640.
        dr_clamp_move_rect(0, rect(0.0, 0.0, 1000.0, 1000.0), 1920.0, 1080.0, &mut out);
        assert_eq!(out, rect(0.0, 0.0, 640.0, 640.0));
        // Positions clamp into the screen.
        dr_clamp_move_rect(
            0,
            rect(5000.0, -50.0, 100.0, 100.0),
            1920.0,
            1080.0,
            &mut out,
        );
        assert_eq!(out, rect(1820.0, 0.0, 100.0, 100.0));
        // Invalid input yields a zero rect.
        dr_clamp_move_rect(6, rect(0.0, 0.0, 100.0, 100.0), 1920.0, 1080.0, &mut out);
        assert_eq!(out, rect(0.0, 0.0, 0.0, 0.0));
        dr_clamp_move_rect(0, rect(0.0, 0.0, 100.0, 100.0), 100.0, 1080.0, &mut out);
        assert_eq!(out, rect(0.0, 0.0, 0.0, 0.0));
        dr_clamp_move_rect(0, rect(0.0, 0.0, 100.0, 100.0), f32::NAN, 1080.0, &mut out);
        assert_eq!(out, rect(0.0, 0.0, 0.0, 0.0));
    }

    #[test]
    fn resolve_store_round_trip() {
        let native = rect(0.0, 0.0, 200.0, 100.0);
        let placement = MovePlacement {
            custom: true,
            x: 0.5,
            y: 0.5,
            width: 400.0,
            height: 300.0,
        };
        let mut resolved = MoveRect::default();
        dr_resolve_move_rect(0, &placement, native, 1920.0, 1080.0, &mut resolved);
        assert_eq!(resolved, rect(760.0, 440.0, 400.0, 200.0));
        let mut stored = MovePlacement::default();
        dr_store_move_rect(0, resolved, 1920.0, 1080.0, &mut stored);
        assert!(stored.custom);
        assert_eq!(stored.x, 0.5);
        assert_eq!(stored.y, 0.5);
        assert_eq!(stored.width, 400.0);
        assert_eq!(stored.height, 200.0);
        // Non-custom placements pass the native rect through.
        let plain = MovePlacement::default();
        dr_resolve_move_rect(0, &plain, native, 1920.0, 1080.0, &mut resolved);
        assert_eq!(resolved, native);
        // All six panels are resizable, so their dimensions are stored.
        dr_store_move_rect(
            3,
            rect(10.0, 20.0, 300.0, 150.0),
            1920.0,
            1080.0,
            &mut stored,
        );
        assert_eq!(stored.width, 300.0);
        assert_eq!(stored.height, 150.0);
        // An out-of-range panel clamps to an invalid rect and stores defaults.
        dr_store_move_rect(
            6,
            rect(10.0, 20.0, 300.0, 150.0),
            1920.0,
            1080.0,
            &mut stored,
        );
        assert_eq!(stored, MovePlacement::default());
        // Invalid rects store a default placement.
        dr_store_move_rect(0, rect(0.0, 0.0, 0.0, 0.0), 1920.0, 1080.0, &mut stored);
        assert_eq!(stored, MovePlacement::default());
    }

    #[test]
    fn projection() {
        let mut p = MoveProjection::default();
        dr_move_projection_around(0.5, 0.5, 2.0, 2.0, 100.0, 100.0, &mut p);
        assert_eq!(p.sx, 2.0);
        assert_eq!(p.sy, 2.0);
        assert_eq!(p.tx, 0.99);
        assert_eq!(p.ty, -0.99);
        let identity = [
            1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0,
        ];
        let mut out = [0.0f32; 16];
        dr_move_projection_apply(&p, &identity, &mut out);
        assert_eq!(out[0], 2.0);
        assert_eq!(out[1], 0.0);
        assert_eq!(out[4], 0.0);
        assert_eq!(out[5], 2.0);
        assert_eq!(out[8], 0.0);
        assert_eq!(out[9], 0.0);
        // Every row has its first two columns rewritten, including the last.
        assert_eq!(out[12], 0.99);
        assert_eq!(out[13], -0.99);
        assert_eq!(out[2], 0.0);
        assert_eq!(out[3], 0.0);
        assert_eq!(out[14], 0.0);
        assert_eq!(out[15], 1.0);
        // A matrix with translation in the last column.
        let mut m = identity;
        m[3] = 10.0;
        m[7] = 20.0;
        dr_move_projection_apply(&p, &m, &mut out);
        assert_eq!(out[0], 1.0 * 2.0 + 10.0 * 0.99);
        assert_eq!(out[1], 0.0 * 2.0 + 10.0 * -0.99);
        assert_eq!(out[4], 0.0 * 2.0 + 20.0 * 0.99);
        assert_eq!(out[5], 1.0 * 2.0 + 20.0 * -0.99);
    }

    #[test]
    fn g9_directed_cases() {
        let mut buf = [0u8; 32];
        let mut text = |v: f32| {
            let len = format_g9(v, &mut buf);
            core::str::from_utf8(&buf[..len]).unwrap().to_string()
        };
        assert_eq!(text(0.0), "0");
        assert_eq!(text(-0.0), "-0");
        assert_eq!(text(1.0), "1");
        assert_eq!(text(-1.0), "-1");
        assert_eq!(text(0.5), "0.5");
        assert_eq!(text(100.0), "100");
        assert_eq!(text(100000000.0), "100000000");
        assert_eq!(text(1000000000.0), "1e+09");
        assert_eq!(text(0.0001), "9.99999975e-05");
        assert_eq!(text(0.00001), "9.99999975e-06");
        assert_eq!(text(0.1), "0.100000001");
        assert_eq!(text(16384.0), "16384");
        assert_eq!(text(0.25), "0.25");
        assert_eq!(text(320.0), "320");
        assert_eq!(text(1.001_953_1), "1.00195312"); // exact tie, rounds to even
        assert_eq!(text(1.005_859_4), "1.00585938"); // exact tie, rounds up to even
        assert_eq!(text(-2.5), "-2.5");
        assert_eq!(text(123_456.79), "123456.789");
        assert_eq!(text(f32::MAX), "3.40282347e+38");
        assert_eq!(text(f32::from_bits(1)), "1.40129846e-45");
    }

    // Reference %g with precision 9 built on std formatting (correctly
    // rounded), used to cross-check the no_std formatter.
    fn ref_g9(v: f32) -> String {
        if v == 0.0 {
            return if v.is_sign_negative() {
                "-0".to_string()
            } else {
                "0".to_string()
            };
        }
        let negative = v.is_sign_negative();
        let d = (v as f64).abs();
        let sci = format!("{:.8e}", d);
        let epos = sci.find('e').unwrap();
        let exp: i32 = sci[epos + 1..].parse().unwrap();
        let digits: String = sci[..epos].chars().filter(|c| c.is_ascii_digit()).collect();
        assert_eq!(digits.len(), 9);
        let sign = if negative { "-" } else { "" };
        if !(-4..9).contains(&exp) {
            let mut frac: String = digits[1..].to_string();
            while frac.ends_with('0') {
                frac.pop();
            }
            let mantissa = if frac.is_empty() {
                digits[..1].to_string()
            } else {
                format!("{}.{}", &digits[..1], frac)
            };
            format!(
                "{}{}e{}{:02}",
                sign,
                mantissa,
                if exp < 0 { '-' } else { '+' },
                exp.abs()
            )
        } else if exp >= 0 {
            let int_part = &digits[..=exp as usize];
            let mut frac: String = digits[exp as usize + 1..].to_string();
            while frac.ends_with('0') {
                frac.pop();
            }
            if frac.is_empty() {
                format!("{}{}", sign, int_part)
            } else {
                format!("{}{}.{}", sign, int_part, frac)
            }
        } else {
            let zeros = "0".repeat((-exp - 1) as usize);
            let mut frac: String = format!("{}{}", zeros, digits);
            while frac.ends_with('0') {
                frac.pop();
            }
            format!("{}0.{}", sign, frac)
        }
    }

    #[test]
    fn g9_matches_std_reference() {
        let mut buf = [0u8; 32];
        let mut state = 0x1234_5678u32;
        let mut checked = 0;
        for _ in 0..500_000 {
            state = state.wrapping_mul(1664525).wrapping_add(1013904223);
            let v = f32::from_bits(state);
            if !v.is_finite() {
                continue;
            }
            let len = format_g9(v, &mut buf);
            let actual = core::str::from_utf8(&buf[..len]).unwrap();
            assert_eq!(actual, ref_g9(v), "v={v:?} bits={:#x}", v.to_bits());
            checked += 1;
        }
        assert!(checked > 400_000);
        // Directed sweep around powers of ten and small fractions.
        for bits in 0x0000_0001u32..0x7f80_0000 {
            if bits % 7919 != 0 {
                continue;
            }
            let v = f32::from_bits(bits);
            let len = format_g9(v, &mut buf);
            let actual = core::str::from_utf8(&buf[..len]).unwrap();
            assert_eq!(actual, ref_g9(v), "v={v:?} bits={bits:#x}");
        }
    }

    #[test]
    fn settings_write_exact_text() {
        let mut out = [0u8; 600];
        let mut write = |settings: &MoveLayoutSettings| {
            let len = layout_write(settings, &mut out);
            core::str::from_utf8(&out[..len]).unwrap().to_string()
        };
        assert_eq!(
            write(&MoveLayoutSettings::default()),
            "2 1\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n"
        );
        let mut settings = MoveLayoutSettings {
            enabled: false,
            ..Default::default()
        };
        settings.panels[0] = MovePlacement {
            custom: true,
            x: 0.5,
            y: 0.25,
            width: 320.0,
            height: 200.0,
        };
        assert_eq!(
            write(&settings),
            "2 0\n1 0.5 0.25 320 200\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n"
        );
        // Invalid panel: nothing is produced.
        settings.panels[1].width = -1.0;
        assert_eq!(layout_write(&settings, &mut out), 0);
    }

    #[test]
    fn settings_load() {
        let mut settings = MoveLayoutSettings::default();
        let load = |settings: &mut MoveLayoutSettings, text: &str| unsafe {
            dr_layout_load(settings, text.as_ptr(), text.len())
        };
        let text = "2 1\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n";
        assert!(load(&mut settings, text));
        assert_eq!(settings, MoveLayoutSettings::default());
        // Version 1 reads five panels and leaves Buffs at its default.
        let v1 = "1 0\n1 0.5 0.25 320 200\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n";
        assert!(load(&mut settings, v1));
        assert!(!settings.enabled);
        assert!(settings.panels[0].custom);
        assert_eq!(settings.panels[0].x, 0.5);
        assert!(!settings.panels[5].custom);
        // Round trip through Write.
        let mut written = [0u8; 600];
        let len = layout_write(&settings, &mut written);
        let mut reloaded = MoveLayoutSettings::default();
        assert!(load(
            &mut reloaded,
            core::str::from_utf8(&written[..len]).unwrap()
        ));
        assert_eq!(reloaded, settings);
        // Rejections.
        assert!(!load(&mut settings, ""));
        assert!(!load(&mut settings, "3 1\n0 0 0 0 0\n"));
        assert!(!load(&mut settings, "2 2\n0 0 0 0 0\n"));
        assert!(!load(&mut settings, "2 1\n2 0 0 0 0\n")); // custom > 1
        assert!(!load(&mut settings, "2 1\n0 0 0 -1 0\n")); // invalid panel
        assert!(!load(&mut settings, "2 1\n0 0 0 0 0\njunk")); // trailing garbage
        assert!(!load(&mut settings, "2 1\n0 0 0 0")); // missing panel
                                                       // Failure leaves the settings unchanged.
        let before = settings;
        assert!(!load(&mut settings, "garbage"));
        assert_eq!(settings, before);
        // "-0" parses as zero for the flag fields.
        assert!(load(
            &mut settings,
            "2 -0\n-0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n"
        ));
        assert!(!settings.enabled);
        // Tokens may abut signs without whitespace, like iostream extraction.
        assert!(load(
            &mut settings,
            "2 1\n0+0.5+0.25+320+200\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n"
        ));
        assert_eq!(settings.panels[0].x, 0.5);
        assert_eq!(settings.panels[0].y, 0.25);
        assert_eq!(settings.panels[0].width, 320.0);
        assert_eq!(settings.panels[0].height, 200.0);
        // A negative component abuts its sign but then fails panel validation.
        assert!(!load(
            &mut settings,
            "2 1\n0 0.5-0.25 320 200\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n0 0 0 0 0\n"
        ));
    }
}
