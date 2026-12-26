//! Port of Source/sally_sam.h: vendor/map geometry, map projection and vendor
//! labels for the Sally/Sam finder. No allocation; labels are written into
//! caller buffers. `std::min`/`std::max`/`std::hypot` semantics (including NaN
//! propagation) are reproduced exactly without std.

#[repr(u32)]
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
#[allow(dead_code)] // Discriminants are supplied by the native UI.
pub enum Kind {
    Sally = 0,
    NormalSally = 1,
    KcSally = 2,
    MythicSally = 3,
    UniqueSam = 4,
    MythicSam = 5,
}

pub const NAMES: [&[u8]; 6] = [
    b"Sally",
    b"Normal Sally",
    b"KC Sally",
    b"Mythic Sally",
    b"Unique Sam",
    b"Mythic Sam",
];

const CATEGORIES: [&[u8]; 9] = [
    b"1H",
    b"2H",
    b"Shield",
    b"Body",
    b"Shoulders",
    b"Helm",
    b"Gloves",
    b"Boots",
    b"Jewelry",
];

#[repr(C)]
#[derive(Clone, Copy, Default, PartialEq, Debug)]
pub struct Point {
    pub x: f32,
    pub y: f32,
}

#[repr(C)]
#[derive(Clone, Copy, Default, PartialEq, Debug)]
pub struct Rect {
    pub left: f32,
    pub top: f32,
    pub right: f32,
    pub bottom: f32,
}

impl Rect {
    pub fn width(&self) -> f32 {
        self.right - self.left
    }

    pub fn height(&self) -> f32 {
        self.bottom - self.top
    }

    pub fn valid(&self) -> bool {
        self.width() > 8.0
            && self.width() <= 32768.0
            && self.height() > 8.0
            && self.height() <= 32768.0
    }
}

#[repr(C)]
#[derive(Clone, Copy, PartialEq, Debug)]
pub struct Vendor {
    pub kind: Kind,
    pub offers: u16,
    pub position: Point,
}

impl Default for Vendor {
    fn default() -> Self {
        Self {
            kind: Kind::Sally,
            offers: 0,
            position: Point::default(),
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Map {
    pub zone: usize,
    pub manager: usize,
    pub character: u32,
    pub seed: u32,
    pub mode: u32,
    pub zoom: u32,
    pub rect: Rect,
    pub bounds: Rect,
    pub player: Point,
    pub screen: Point,
}

impl Map {
    pub fn same_area(&self, other: &Map) -> bool {
        self.zone == other.zone
            && self.manager == other.manager
            && self.character == other.character
            && self.seed == other.seed
    }
}

#[no_mangle]
pub extern "C" fn dr_sally_rect_valid(rect: &Rect) -> bool {
    rect.valid()
}

#[no_mangle]
pub extern "C" fn dr_sally_same_area(first: &Map, other: &Map) -> bool {
    first.same_area(other)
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

// floor(sqrt(n)) rounded to nearest; sqrt of an integer is never exactly
// halfway, so there are no ties.
fn isqrt_round_u128(n: u128) -> u128 {
    let mut lo = 0u128;
    let mut hi = 1u128 << 44; // greater than sqrt(n) for every n used here
    while lo + 1 < hi {
        let mid = (lo + hi) / 2;
        if mid * mid <= n {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    // Round up iff the fractional part is at least 0.5, i.e. n - lo^2 > lo.
    if n - lo * lo > lo {
        lo + 1
    } else {
        lo
    }
}

// Correctly rounded square root for finite non-negative f32, without std.
fn sqrt_f32(x: f32) -> f32 {
    if x.is_nan() || x.is_infinite() {
        return x;
    }
    if x < 0.0 {
        return f32::NAN;
    }
    if x == 0.0 {
        return x; // preserves -0.0
    }
    let bits = x.to_bits();
    let exp_field = ((bits >> 23) & 0xff) as i32;
    let (m, e): (u64, i32) = if exp_field == 0 {
        ((bits & 0x7f_ffff) as u64, -149) // denormal: mantissa * 2^-149
    } else {
        (
            ((bits & 0x7f_ffff) | 0x80_0000) as u64,
            exp_field - 127 - 23,
        )
    };
    // x = m * 2^e with 1 <= m < 2^24; make the exponent even.
    let (m2, e2) = if e % 2 == 0 { (m, e) } else { (m * 2, e - 1) };
    // sqrt(x) = sqrt(m2) * 2^(e2/2). Compute s = round(sqrt(m2 << 60)), which
    // keeps ~42 significant bits, then round s to the 24-bit f32 significand.
    let n = (m2 as u128) << 60; // m2 < 2^25, so n < 2^85
    let s = isqrt_round_u128(n);
    let bit_len = 128 - s.leading_zeros() as i32; // s >= 2^30 here
    let drop = bit_len - 24;
    let (mut sig, mut exp_adjust) = if drop > 0 {
        let mask = (1u128 << drop) - 1;
        let dropped = s & mask;
        let half = 1u128 << (drop - 1);
        let mut v = s >> drop;
        let round_up = if dropped > half {
            true
        } else if dropped < half {
            false
        } else {
            // Exact tie at this level: the true value is s + f with
            // f in (-0.5, 0.5); the sign of f is decided by n vs s^2.
            match n.cmp(&(s * s)) {
                core::cmp::Ordering::Greater => true, // f > 0: above the tie
                core::cmp::Ordering::Less => false,   // f < 0: below the tie
                core::cmp::Ordering::Equal => v & 1 == 1, // f == 0: ties to even
            }
        };
        if round_up {
            v += 1;
        }
        (v, 0)
    } else {
        (s, 0)
    };
    if sig >= 1 << 24 {
        sig >>= 1;
        exp_adjust += 1;
    }
    // value = sig * 2^(e2/2 - 30 + drop + exp_adjust); normalize sig.
    let sig = sig as u64;
    let lead = 63 - sig.leading_zeros() as i32; // sig > 0
    let mantissa = ((sig << (23 - lead)) & 0x7f_ffff) as u32;
    let exp_field = e2 / 2 - 30 + drop + exp_adjust + lead + 127;
    debug_assert!((1..=254).contains(&exp_field));
    f32::from_bits(((exp_field as u32) << 23) | mantissa)
}

// std::hypot(float, float): scaled form with a correctly rounded sqrt, matching
// the C runtime's algorithm (inf beats NaN, per C99).
fn hypot_f32(x: f32, y: f32) -> f32 {
    let (ax, ay) = (x.abs(), y.abs());
    if ax.is_infinite() || ay.is_infinite() {
        return f32::INFINITY;
    }
    if ax.is_nan() || ay.is_nan() {
        return f32::NAN;
    }
    let (hi, lo) = if ax >= ay { (ax, ay) } else { (ay, ax) };
    if hi == 0.0 {
        return 0.0;
    }
    let r = lo / hi;
    hi * sqrt_f32(1.0 + r * r)
}

#[no_mangle]
pub extern "C" fn dr_sally_project(
    map: &Map,
    position: Point,
    inset: f32,
    edge: &mut bool,
    out: &mut Point,
) {
    let w = map.rect.width();
    let h = map.rect.height();
    let mut center = map.player;
    let mut sx = cpp_min(w, h) / (70.0 * map.zoom as f32);
    let mut sy = sx;
    if map.mode == 3 {
        let span = cpp_max(map.bounds.width(), map.bounds.height());
        let size = cpp_max(2000.0, span);
        center = Point {
            x: map.bounds.right - span * 0.5,
            y: map.bounds.bottom - span * 0.5,
        };
        sx = w * map.screen.y / (size * map.screen.x);
        sy = h / size;
    }
    let mut offset = Point {
        x: (position.x - center.x) * sx,
        y: (center.y - position.y) * sy,
    };
    let x_limit = cpp_max(1.0, w * 0.5 - inset);
    let y_limit = cpp_max(1.0, h * 0.5 - inset);
    let limit = if map.mode == 2 {
        hypot_f32(offset.x, offset.y) / cpp_min(x_limit, y_limit)
    } else {
        cpp_max(offset.x.abs() / x_limit, offset.y.abs() / y_limit)
    };
    *edge = limit > 1.0;
    if *edge {
        offset.x /= limit;
        offset.y /= limit;
    }
    *out = Point {
        x: map.rect.left + w * 0.5 + offset.x,
        y: map.rect.top + h * 0.5 + offset.y,
    };
}

unsafe fn copy_into(out: *mut u8, pos: usize, bytes: &[u8]) -> usize {
    unsafe { core::ptr::copy_nonoverlapping(bytes.as_ptr(), out.add(pos), bytes.len()) };
    pos + bytes.len()
}

/// Writes the vendor label (vendor name plus offered categories) into `out`
/// and returns its length. Returns 0 when `kind` is out of range or `out` is
/// too small, in which case nothing is written.
#[no_mangle]
pub unsafe extern "C" fn dr_sally_label(vendor: &Vendor, out: *mut u8, capacity: usize) -> usize {
    let kind = vendor.kind as u32 as usize;
    if kind >= NAMES.len() {
        return 0;
    }
    let mut text = [0u8; 128];
    let mut len = 0;
    len = unsafe { copy_into(text.as_mut_ptr(), len, NAMES[kind]) };
    let mut first = true;
    for (i, category) in CATEGORIES.iter().enumerate() {
        if vendor.offers & (1u16 << i) != 0 {
            len = unsafe { copy_into(text.as_mut_ptr(), len, if first { b"\n" } else { b" / " }) };
            len = unsafe { copy_into(text.as_mut_ptr(), len, category) };
            first = false;
        }
    }
    if out.is_null() || capacity < len {
        return 0;
    }
    unsafe { core::ptr::copy_nonoverlapping(text.as_ptr(), out, len) };
    len
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sqrt_is_correctly_rounded() {
        // Directed cases.
        assert_eq!(sqrt_f32(0.0).to_bits(), 0.0f32.to_bits());
        assert_eq!(sqrt_f32(-0.0).to_bits(), (-0.0f32).to_bits());
        assert_eq!(sqrt_f32(4.0), 2.0);
        assert_eq!(sqrt_f32(2.0), 2.0f32.sqrt());
        assert!(sqrt_f32(-1.0).is_nan());
        assert_eq!(sqrt_f32(f32::INFINITY), f32::INFINITY);
        assert!(sqrt_f32(f32::NAN).is_nan());
        // Random finite non-negative values, including denormals.
        let mut state = 0x1234_5678u32;
        let mut mismatches = 0;
        for _ in 0..200_000 {
            state = state.wrapping_mul(1664525).wrapping_add(1013904223);
            let x = f32::from_bits(state & 0x7f80_0000 | (state & 0x007f_ffff));
            if !x.is_finite() || x < 0.0 {
                continue;
            }
            if sqrt_f32(x).to_bits() != x.sqrt().to_bits() {
                mismatches += 1;
            }
        }
        assert_eq!(mismatches, 0);
        // Denormal sweep.
        for bits in (1..0x0080_0000u32).step_by(997) {
            let x = f32::from_bits(bits);
            assert_eq!(sqrt_f32(x).to_bits(), x.sqrt().to_bits(), "bits={bits:#x}");
        }
    }

    #[test]
    fn hypot_matches_scaled_form() {
        assert_eq!(hypot_f32(3.0, 4.0), 5.0);
        assert_eq!(hypot_f32(0.0, 0.0), 0.0);
        assert_eq!(hypot_f32(f32::INFINITY, f32::NAN), f32::INFINITY);
        assert!(hypot_f32(f32::NAN, 1.0).is_nan());
        let mut state = 0x9e37_79b9u32;
        for _ in 0..100_000 {
            state = state.wrapping_mul(1664525).wrapping_add(1013904223);
            let x = f32::from_bits(state);
            state = state.wrapping_mul(1664525).wrapping_add(1013904223);
            let y = f32::from_bits(state);
            if !x.is_finite() || !y.is_finite() {
                continue;
            }
            let (ax, ay) = (x.abs(), y.abs());
            let (hi, lo) = if ax >= ay { (ax, ay) } else { (ay, ax) };
            let expected = if hi == 0.0 {
                0.0
            } else {
                let r = lo / hi;
                hi * (1.0 + r * r).sqrt()
            };
            assert_eq!(hypot_f32(x, y).to_bits(), expected.to_bits());
        }
    }

    #[test]
    fn rect_and_map_rules() {
        assert!(Rect {
            left: 0.0,
            top: 0.0,
            right: 100.0,
            bottom: 100.0
        }
        .valid());
        assert!(!Rect {
            left: 0.0,
            top: 0.0,
            right: 8.0,
            bottom: 100.0
        }
        .valid());
        assert!(!Rect {
            left: 0.0,
            top: 0.0,
            right: 32769.0,
            bottom: 100.0
        }
        .valid());
        assert!(!Rect {
            left: 0.0,
            top: 0.0,
            right: f32::NAN,
            bottom: 100.0
        }
        .valid());
        let a = Map {
            zone: 1,
            manager: 2,
            character: 3,
            seed: 4,
            ..Map::default()
        };
        let mut b = a;
        assert!(a.same_area(&b));
        b.mode = 3; // mode and zoom are not part of the area identity
        b.zoom = 500;
        assert!(a.same_area(&b));
        b.seed = 5;
        assert!(!a.same_area(&b));
    }

    fn base_map() -> Map {
        Map {
            zone: 1,
            manager: 2,
            character: 3,
            seed: 4,
            mode: 2,
            zoom: 70,
            rect: Rect {
                left: 0.0,
                top: 0.0,
                right: 100.0,
                bottom: 100.0,
            },
            bounds: Rect::default(),
            player: Point { x: 50.0, y: 50.0 },
            screen: Point {
                x: 1920.0,
                y: 1080.0,
            },
        }
    }

    #[test]
    fn projection_math() {
        let map = base_map();
        let mut out = Point::default();
        // sx = 100 / (70*70); offset.x = 10*sx, offset.y = 0; limits are 50.
        let mut edge = true;
        dr_sally_project(&map, Point { x: 60.0, y: 50.0 }, 0.0, &mut edge, &mut out);
        let sx = 100.0f32 / (70.0 * 70.0);
        assert!(!edge);
        assert_eq!(out.x.to_bits(), (50.0 + 10.0 * sx).to_bits());
        assert_eq!(out.y.to_bits(), 50.0f32.to_bits());
        // Far away positions clamp to the edge in mode 2 (radial limit).
        dr_sally_project(&map, Point { x: 5000.0, y: 50.0 }, 0.0, &mut edge, &mut out);
        assert!(edge);
        let offset_x = (5000.0 - 50.0) * sx;
        let limit = offset_x / 50.0; // hypot(offset.x, 0) / min(50, 50)
        assert_eq!(out.x.to_bits(), (50.0 + offset_x / limit).to_bits());
        assert_eq!(out.y.to_bits(), 50.0f32.to_bits());
        // Mode 3 recenters on the bounds span.
        let mut map3 = base_map();
        map3.mode = 3;
        map3.bounds = Rect {
            left: 0.0,
            top: 0.0,
            right: 4000.0,
            bottom: 3000.0,
        };
        dr_sally_project(
            &map3,
            Point {
                x: 2000.0,
                y: 1500.0,
            },
            0.0,
            &mut edge,
            &mut out,
        );
        // span = 4000, size = 4000, center = (4000-2000, 3000-2000) = (2000, 1000)
        // sx = 100*1080/(4000*1920), sy = 100/4000; offset = (0, (1000-1500)*sy)
        let sx3 = 100.0 * 1080.0 / (4000.0 * 1920.0);
        let sy3 = 100.0 / 4000.0;
        let off_y: f32 = (1000.0 - 1500.0) * sy3;
        let x_limit = cpp_max(1.0, 100.0 * 0.5);
        let y_limit = x_limit;
        let limit = cpp_max(0.0 / x_limit, off_y.abs() / y_limit);
        let expected_y = if limit > 1.0 {
            50.0 + off_y / limit
        } else {
            50.0 + off_y
        };
        assert!(!edge || limit > 1.0);
        assert_eq!(out.y.to_bits(), expected_y.to_bits());
        let _ = sx3;
    }

    #[test]
    fn labels() {
        let mut out = [0u8; 128];
        let mut label = |vendor: &Vendor| {
            let len = unsafe { dr_sally_label(vendor, out.as_mut_ptr(), 128) };
            core::str::from_utf8(&out[..len]).unwrap().to_string()
        };
        assert_eq!(label(&Vendor::default()), "Sally");
        let vendor = Vendor {
            kind: Kind::MythicSam,
            offers: 0b1_0000_0011,
            position: Point::default(),
        };
        // bits 0, 1 and 8: 1H, 2H and Jewelry.
        assert_eq!(label(&vendor), "Mythic Sam\n1H / 2H / Jewelry");
        let all = Vendor {
            kind: Kind::Sally,
            offers: 0x1ff,
            position: Point::default(),
        };
        assert_eq!(
            label(&all),
            "Sally\n1H / 2H / Shield / Body / Shoulders / Helm / Gloves / Boots / Jewelry"
        );
        // Buffer contract.
        let len = unsafe { dr_sally_label(&all, out.as_mut_ptr(), 4) };
        assert_eq!(len, 0);
        // Note: an out-of-range `kind` discriminant is rejected by the guard in
        // dr_sally_label instead of indexing NAMES out of bounds (the C++
        // original would read out of bounds there).
    }
}
