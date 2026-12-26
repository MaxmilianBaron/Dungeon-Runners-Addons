//! Port of Source/character_sheet.h: character sheet geometry, critical/stun/
//! damage resistance math and frame validation. No allocation; C++ entry points
//! are exposed as `dr_*` extern "C" functions with `#[repr(C)]` data types.

pub const CHARACTER_SHEET_EXTRA_HEIGHT: i32 = 44;

#[repr(C)]
#[derive(Clone, Copy, Default, PartialEq, Debug)]
pub struct SheetRect {
    pub x: f32,
    pub y: f32,
    pub w: f32,
    pub h: f32,
}

#[repr(C)]
#[derive(Clone, Copy, Default, PartialEq, Debug)]
pub struct SheetQuad {
    pub left: i32,
    pub top: i32,
    pub right: i32,
    pub bottom: i32,
}

#[repr(C)]
#[derive(Clone, Copy, Default, PartialEq, Debug)]
pub struct SheetVisualPart {
    pub source: SheetQuad,
    pub destination: SheetQuad,
}

#[repr(C)]
#[derive(Clone, Copy, Default, PartialEq, Debug)]
pub struct SheetResistance {
    pub bounds: SheetRect,
    pub valid: bool,
    pub weapon: i32,
    pub magic: i32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct CharacterSheetFrame {
    pub visible: bool,
    pub critical_valid: bool,
    pub magic_critical_valid: bool,
    pub movement_valid: bool,
    pub stun_resist_valid: bool,
    pub pvp: bool,
    pub cells: [SheetRect; 8],
    pub section: SheetRect,
    pub opacity: f32,
    pub critical: i32,
    pub magic_critical: i32,
    pub movement: f64,
    pub stun_resist: f64,
    pub magic_skills: [u8; 1536],
    pub resistances: [SheetResistance; 5],
}

// Matches the C++ default member initializers (notably opacity = 1).
impl Default for CharacterSheetFrame {
    fn default() -> Self {
        Self {
            visible: false,
            critical_valid: false,
            magic_critical_valid: false,
            movement_valid: false,
            stun_resist_valid: false,
            pvp: false,
            cells: [SheetRect::default(); 8],
            section: SheetRect::default(),
            opacity: 1.0,
            critical: 0,
            magic_critical: 0,
            movement: 0.0,
            stun_resist: 0.0,
            magic_skills: [0; 1536],
            resistances: [SheetResistance::default(); 5],
        }
    }
}

#[no_mangle]
pub extern "C" fn dr_sheet_visual_parts(
    area: &SheetQuad,
    parts: &mut [SheetVisualPart; 3],
) -> bool {
    if area.left != 0
        || area.top != 0
        || area.right != 400
        || area.bottom != 610 + CHARACTER_SHEET_EXTRA_HEIGHT
    {
        return false;
    }
    *parts = [
        SheetVisualPart {
            source: SheetQuad {
                left: 0,
                top: 0,
                right: 400,
                bottom: 460,
            },
            destination: SheetQuad {
                left: 0,
                top: 0,
                right: 400,
                bottom: 460,
            },
        },
        SheetVisualPart {
            source: SheetQuad {
                left: 0,
                top: 460,
                right: 400,
                bottom: 461,
            },
            destination: SheetQuad {
                left: 0,
                top: 460,
                right: 400,
                bottom: 460 + CHARACTER_SHEET_EXTRA_HEIGHT,
            },
        },
        SheetVisualPart {
            source: SheetQuad {
                left: 0,
                top: 460,
                right: 400,
                bottom: 610,
            },
            destination: SheetQuad {
                left: 0,
                top: 460 + CHARACTER_SHEET_EXTRA_HEIGHT,
                right: 400,
                bottom: 610 + CHARACTER_SHEET_EXTRA_HEIGHT,
            },
        },
    ];
    true
}

#[no_mangle]
pub extern "C" fn dr_sheet_critical(
    base: i32,
    melee: i32,
    ranged: i32,
    one_hand: i32,
    two_hand: i32,
    kind: u8,
    result: &mut i32,
) -> bool {
    for value in [base, melee, ranged, one_hand, two_hand] {
        if !(-100000..=100000).contains(&value) {
            return false;
        }
    }
    let bonus: i64 = match kind {
        1 => melee as i64,
        3 | 9 | 13 => ranged as i64,
        5 => melee as i64 + one_hand as i64,
        6 | 8 => melee as i64 + two_hand as i64,
        _ => 0,
    };
    let fixed_base = base as i64 * 256;
    let product = fixed_base * (bonus * 256 / 100);
    // Floor division by 256, written exactly as the C++ expression.
    let increment = if product >= 0 {
        product / 256
    } else {
        -((-product + 255) / 256)
    };
    *result = (fixed_base + increment).clamp(0, 25600) as i32;
    true
}

#[no_mangle]
pub extern "C" fn dr_sheet_critical_probability(threshold: i32) -> f64 {
    const OUTCOMES: u64 = 1u64 << 32;
    const RANGE: u64 = 25700;
    let count = threshold.clamp(0, 23040) as u64;
    (((OUTCOMES / RANGE) * count + (OUTCOMES % RANGE).min(count)) as f64) * 100.0 / OUTCOMES as f64
}

#[no_mangle]
pub extern "C" fn dr_sheet_critical_percent(critical: i32, pvp: bool) -> f64 {
    // wrapping_mul keeps direct calls with out-of-range input panic-free; the
    // validated range never overflows.
    dr_sheet_critical_probability(if pvp {
        critical.wrapping_mul(3) / 4
    } else {
        critical
    })
}

#[no_mangle]
pub extern "C" fn dr_sheet_magic_critical(
    base: i32,
    bonus: i32,
    pvp: bool,
    result: &mut i32,
    multiplier: i32,
) -> bool {
    if !(-100000..=100000).contains(&base)
        || !(-100000..=100000).contains(&bonus)
        || !(0..=25600).contains(&multiplier)
    {
        return false;
    }
    let fixed_base = base as i64 * 256;
    let product = fixed_base * (bonus as i64 * 256 / 100);
    let increment = if product >= 0 {
        product / 256
    } else {
        -((-product + 255) / 256)
    };
    let mut threshold = fixed_base + increment;
    if threshold < i32::MIN as i64 || threshold > i32::MAX as i64 {
        return false;
    }
    let scaled_skill = threshold * multiplier as i64;
    threshold = if scaled_skill >= 0 {
        scaled_skill / 256
    } else {
        -((-scaled_skill + 255) / 256)
    };
    if threshold < i32::MIN as i64 || threshold > i32::MAX as i64 {
        return false;
    }
    if pvp {
        let scaled = threshold * 192;
        threshold = if scaled >= 0 {
            scaled / 256
        } else {
            -((-scaled + 255) / 256)
        };
    }
    *result = threshold.clamp(0, 23040) as i32;
    true
}

#[no_mangle]
pub extern "C" fn dr_sheet_stun_resist(aggregate: i32, pvp: bool, percent: &mut f64) -> bool {
    if !(-100000..=100000).contains(&aggregate) {
        return false;
    }
    // The range check above bounds the products, so they cannot overflow.
    let threshold = if pvp {
        (aggregate * 128).clamp(1280, 25600)
    } else {
        (aggregate * 256).clamp(1280, 23040)
    };
    *percent = threshold as f64 / 256.0;
    true
}

#[no_mangle]
pub extern "C" fn dr_sheet_damage_resist(
    elemental: i32,
    general: i32,
    magic: i32,
    level: u16,
    pvp: bool,
    spell: bool,
    spell_floor: bool,
    immune: bool,
    result: &mut i32,
) -> bool {
    if level == 0 {
        return false;
    }
    for value in [elemental, general, magic] {
        if !(-100000..=100000).contains(&value) {
            return false;
        }
    }
    if immune {
        *result = 25600;
        return true;
    }
    let aggregate = elemental as i64 + general as i64 + if spell { magic as i64 } else { 0 };
    let mut threshold = (aggregate * 256 / (level as i64 * 13)) * if pvp { 35 } else { 75 };
    if !pvp && spell && spell_floor && threshold > 0 && threshold < 1280 {
        threshold = 1280;
    }
    *result = threshold.clamp(0, 23040) as i32;
    true
}

fn valid_rect(r: &SheetRect) -> bool {
    r.x.is_finite()
        && r.y.is_finite()
        && r.w.is_finite()
        && r.h.is_finite()
        && r.x >= 0.0
        && r.y >= 0.0
        && r.w > 0.0
        && r.h > 0.0
        && r.x + r.w <= 1.001
        && r.y + r.h <= 1.001
}

#[no_mangle]
pub extern "C" fn dr_valid_character_sheet(frame: &CharacterSheetFrame) -> bool {
    // magicSkills.back() is the last byte of the fixed buffer.
    if !frame.visible || frame.magic_skills[1535] != 0 {
        return false;
    }
    for cell in &frame.cells {
        if !valid_rect(cell) {
            return false;
        }
    }
    for resistance in &frame.resistances {
        if resistance.valid
            && (!valid_rect(&resistance.bounds)
                || !(0..=25600).contains(&resistance.weapon)
                || !(0..=25600).contains(&resistance.magic))
        {
            return false;
        }
    }
    valid_rect(&frame.section)
        && frame.opacity.is_finite()
        && frame.opacity > 0.0
        && frame.opacity <= 1.0
        && (0..=25600).contains(&frame.critical)
        && (0..=23040).contains(&frame.magic_critical)
        && frame.stun_resist.is_finite()
        && (0.0..=100.0).contains(&frame.stun_resist)
        && frame.movement.is_finite()
        && (0.0..=10000.0).contains(&frame.movement)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn quad(left: i32, top: i32, right: i32, bottom: i32) -> SheetQuad {
        SheetQuad {
            left,
            top,
            right,
            bottom,
        }
    }

    #[test]
    fn visual_parts_match_header() {
        let mut parts = [SheetVisualPart::default(); 3];
        assert!(dr_sheet_visual_parts(&quad(0, 0, 400, 654), &mut parts));
        assert_eq!(parts[0].source, quad(0, 0, 400, 460));
        assert_eq!(parts[0].destination, quad(0, 0, 400, 460));
        assert_eq!(parts[1].source, quad(0, 460, 400, 461));
        assert_eq!(parts[1].destination, quad(0, 460, 400, 504));
        assert_eq!(parts[2].source, quad(0, 460, 400, 610));
        assert_eq!(parts[2].destination, quad(0, 504, 400, 654));
        assert!(!dr_sheet_visual_parts(&quad(0, 0, 400, 610), &mut parts));
        assert!(!dr_sheet_visual_parts(&quad(1, 0, 400, 654), &mut parts));
    }

    #[test]
    fn critical_math() {
        let mut result = -1;
        // No bonus selected: fixed base only, clamped to 25600.
        assert!(dr_sheet_critical(100, 0, 0, 0, 0, 0, &mut result));
        assert_eq!(result, 25600);
        // base=50, melee=50, kind=1: 12800 + floor(12800*128/256) = 19200.
        assert!(dr_sheet_critical(50, 50, 0, 0, 0, 1, &mut result));
        assert_eq!(result, 19200);
        // Negative bonus clamps to zero.
        assert!(dr_sheet_critical(-50, -50, 0, 0, 0, 1, &mut result));
        assert_eq!(result, 0);
        // Floor-division rounding for negative products: 256 + floor(-512/256).
        assert!(dr_sheet_critical(1, -1, 0, 0, 0, 1, &mut result));
        assert_eq!(result, 254);
        // kind 5 adds oneHand, kind 6/8 add twoHand, 3/9/13 use ranged.
        assert!(dr_sheet_critical(10, 10, 20, 30, 40, 5, &mut result));
        let with_one_hand = result;
        assert!(dr_sheet_critical(10, 10, 20, 30, 40, 6, &mut result));
        assert_ne!(with_one_hand, result);
        assert!(dr_sheet_critical(10, 10, 20, 30, 40, 13, &mut result));
        // Out-of-range input is rejected without touching the result.
        result = 77;
        assert!(!dr_sheet_critical(100001, 0, 0, 0, 0, 1, &mut result));
        assert_eq!(result, 77);
    }

    #[test]
    fn critical_probability_bounds() {
        assert_eq!(dr_sheet_critical_probability(0), 0.0);
        assert_eq!(dr_sheet_critical_probability(-5), 0.0);
        let top = dr_sheet_critical_probability(23040);
        assert_eq!(top, dr_sheet_critical_probability(99999));
        assert!((0.0..=100.0).contains(&top));
        // Monotonic non-decreasing over the clamped range.
        let mut previous = 0.0;
        for threshold in (0..=23040).step_by(137) {
            let p = dr_sheet_critical_probability(threshold);
            assert!(p >= previous);
            previous = p;
        }
        // PvP percent uses critical*3/4.
        assert_eq!(
            dr_sheet_critical_percent(1200, true),
            dr_sheet_critical_probability(900)
        );
        assert_eq!(
            dr_sheet_critical_percent(1200, false),
            dr_sheet_critical_probability(1200)
        );
    }

    #[test]
    fn magic_critical_math() {
        let mut result = -1;
        // base=100, bonus=0: threshold 25600, scaled by 256 stays 25600, clamped to 23040.
        assert!(dr_sheet_magic_critical(100, 0, false, &mut result, 256));
        assert_eq!(result, 23040);
        // PvP scales by 192/256: 25600*192/256 = 19200.
        assert!(dr_sheet_magic_critical(100, 0, true, &mut result, 256));
        assert_eq!(result, 19200);
        // Custom multiplier.
        assert!(dr_sheet_magic_critical(100, 0, false, &mut result, 128));
        assert_eq!(result, 12800);
        // Invalid ranges are rejected.
        assert!(!dr_sheet_magic_critical(100, 0, false, &mut result, 25601));
        assert!(!dr_sheet_magic_critical(100001, 0, false, &mut result, 256));
        // Huge base overflows the int32 threshold check.
        assert!(!dr_sheet_magic_critical(
            100000,
            100000,
            false,
            &mut result,
            25600
        ));
    }

    #[test]
    fn stun_resist_clamps() {
        let mut percent = -1.0;
        assert!(dr_sheet_stun_resist(10, false, &mut percent));
        assert_eq!(percent, 10.0);
        assert!(dr_sheet_stun_resist(-100000, false, &mut percent));
        assert_eq!(percent, 5.0);
        assert!(dr_sheet_stun_resist(100000, true, &mut percent));
        assert_eq!(percent, 100.0);
        assert!(!dr_sheet_stun_resist(100001, false, &mut percent));
    }

    #[test]
    fn damage_resist_math() {
        let mut result = -1;
        // aggregate=130, level=10: (130*256/(10*13))*75 = 256*75 = 19200.
        assert!(dr_sheet_damage_resist(
            130,
            0,
            0,
            10,
            false,
            false,
            false,
            false,
            &mut result
        ));
        assert_eq!(result, 19200);
        // Immunity short-circuits.
        assert!(dr_sheet_damage_resist(
            0,
            0,
            0,
            10,
            false,
            false,
            false,
            true,
            &mut result
        ));
        assert_eq!(result, 25600);
        // Spell floor lifts small positive thresholds to 1280.
        assert!(dr_sheet_damage_resist(
            1,
            0,
            0,
            10,
            false,
            true,
            true,
            false,
            &mut result
        ));
        assert_eq!(result, 1280);
        // No floor without the spell flag.
        assert!(dr_sheet_damage_resist(
            1,
            0,
            0,
            10,
            false,
            false,
            true,
            false,
            &mut result
        ));
        assert_eq!(result, 75);
        assert!(!dr_sheet_damage_resist(
            0,
            0,
            0,
            0,
            false,
            false,
            false,
            false,
            &mut result
        ));
        assert!(!dr_sheet_damage_resist(
            100001,
            0,
            0,
            10,
            false,
            false,
            false,
            false,
            &mut result
        ));
    }

    fn valid_frame() -> CharacterSheetFrame {
        let mut frame = CharacterSheetFrame {
            visible: true,
            ..Default::default()
        };
        for cell in frame.cells.iter_mut() {
            *cell = SheetRect {
                x: 0.1,
                y: 0.1,
                w: 0.5,
                h: 0.5,
            };
        }
        frame.section = SheetRect {
            x: 0.0,
            y: 0.0,
            w: 0.5,
            h: 0.5,
        };
        frame.critical = 100;
        frame.magic_critical = 100;
        frame.stun_resist = 50.0;
        frame.movement = 100.0;
        frame
    }

    #[test]
    fn sheet_validation() {
        assert!(dr_valid_character_sheet(&valid_frame()));
        let mut frame = valid_frame();
        frame.visible = false;
        assert!(!dr_valid_character_sheet(&frame));
        let mut frame = valid_frame();
        frame.magic_skills[1535] = 1;
        assert!(!dr_valid_character_sheet(&frame));
        let mut frame = valid_frame();
        frame.cells[3] = SheetRect {
            x: 0.9,
            y: 0.1,
            w: 0.5,
            h: 0.5,
        };
        assert!(!dr_valid_character_sheet(&frame));
        let mut frame = valid_frame();
        frame.cells[0].x = f32::NAN;
        assert!(!dr_valid_character_sheet(&frame));
        let mut frame = valid_frame();
        frame.opacity = 0.0;
        assert!(!dr_valid_character_sheet(&frame));
        let mut frame = valid_frame();
        frame.critical = 25601;
        assert!(!dr_valid_character_sheet(&frame));
        let mut frame = valid_frame();
        frame.magic_critical = 23041;
        assert!(!dr_valid_character_sheet(&frame));
        let mut frame = valid_frame();
        frame.stun_resist = 100.1;
        assert!(!dr_valid_character_sheet(&frame));
        let mut frame = valid_frame();
        frame.movement = f32::INFINITY as f64;
        assert!(!dr_valid_character_sheet(&frame));
        let mut frame = valid_frame();
        frame.resistances[2].valid = true;
        frame.resistances[2].bounds = SheetRect {
            x: 0.1,
            y: 0.1,
            w: 0.2,
            h: 0.2,
        };
        frame.resistances[2].weapon = 25600;
        frame.resistances[2].magic = 0;
        assert!(dr_valid_character_sheet(&frame));
        frame.resistances[2].weapon = -1;
        assert!(!dr_valid_character_sheet(&frame));
        // An invalid (flag-clear) resistance is ignored.
        let mut frame = valid_frame();
        frame.resistances[0].valid = false;
        frame.resistances[0].weapon = -5;
        assert!(dr_valid_character_sheet(&frame));
    }
}
