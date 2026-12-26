//! Port of Source/cooldown_timers.h: timer icon/frame types, style selection,
//! frame validation, the cooldown highlight flash state machine and cooldown
//! text formatting. No allocation; strings are written into caller buffers.

#[repr(C)]
#[derive(Clone, Copy, PartialEq, Debug)]
pub struct TimerIcon {
    pub x: f32,
    pub y: f32,
    pub width: f32,
    pub height: f32,
    pub opacity: f32,
    pub ticks: u32,
    pub control: u32,
    pub source: u32,
    pub alignment: u8,
}

// Matches the C++ default member initializers (notably opacity = 1).
impl Default for TimerIcon {
    fn default() -> Self {
        Self {
            x: 0.0,
            y: 0.0,
            width: 0.0,
            height: 0.0,
            opacity: 1.0,
            ticks: 0,
            control: 0,
            source: 0,
            alignment: 0,
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct TimerFrame<const N: usize> {
    pub icons: [TimerIcon; N],
    pub count: u32,
    pub owner: u32,
    pub zone: u32,
}

impl<const N: usize> Default for TimerFrame<N> {
    fn default() -> Self {
        Self {
            icons: [TimerIcon::default(); N],
            count: 0,
            owner: 0,
            zone: 0,
        }
    }
}

pub type CooldownFrame = TimerFrame<16>;
pub type EffectFrame = TimerFrame<64>;

#[repr(C)]
#[derive(Clone, Copy, Default, PartialEq, Debug)]
pub struct TimerTextStyle {
    pub red: u8,
    pub green: u8,
    pub blue: u8,
    pub scale: f32,
}

#[no_mangle]
pub extern "C" fn dr_timer_style(ticks: u32, out: &mut TimerTextStyle) {
    *out = if ticks != 0 && ticks < 90 {
        TimerTextStyle {
            red: 255,
            green: 70,
            blue: 65,
            scale: 0.59,
        }
    } else if ticks != 0 && ticks < 300 {
        TimerTextStyle {
            red: 251,
            green: 187,
            blue: 6,
            scale: 0.56,
        }
    } else {
        TimerTextStyle {
            red: 239,
            green: 230,
            blue: 207,
            scale: 0.54,
        }
    };
}

fn valid_timer_cells(icons: &[TimerIcon], count: usize, owner: u32, zone: u32) -> bool {
    if count > icons.len() || (count != 0 && (owner == 0 || zone == 0)) {
        return false;
    }
    for i in 0..count {
        let Some(&icon) = icons.get(i) else {
            return false;
        };
        if !icon.x.is_finite()
            || !icon.y.is_finite()
            || !icon.width.is_finite()
            || !icon.height.is_finite()
            || !icon.opacity.is_finite()
            || icon.x < 0.0
            || icon.y < 0.0
            || icon.width <= 0.0
            || icon.height <= 0.0
            || icon.x + icon.width > 1.0
            || icon.y + icon.height > 1.0
            || icon.opacity <= 0.0
            || icon.opacity > 1.0
            || icon.control == 0
            || icon.source == 0
            || icon.alignment > 2
        {
            return false;
        }
        for previous in icons.iter().take(i) {
            if previous.control == icon.control {
                return false;
            }
        }
    }
    true
}

fn valid_timer_frame<const N: usize>(frame: &TimerFrame<N>) -> bool {
    valid_timer_cells(&frame.icons, frame.count as usize, frame.owner, frame.zone)
}

#[no_mangle]
pub extern "C" fn dr_valid_cooldown_frame(frame: &CooldownFrame) -> bool {
    valid_timer_frame(frame)
}

#[no_mangle]
pub extern "C" fn dr_valid_effect_frame(frame: &EffectFrame) -> bool {
    valid_timer_frame(frame)
}

/// Validates a timer frame whose array capacity is supplied by the caller.
#[no_mangle]
pub unsafe extern "C" fn dr_valid_timer_frame(
    icons: *const TimerIcon,
    count: u32,
    owner: u32,
    zone: u32,
    capacity: usize,
) -> bool {
    if (count as usize > capacity) || (capacity != 0 && icons.is_null()) {
        return false;
    }
    let icons = if capacity == 0 {
        &[]
    } else {
        unsafe { core::slice::from_raw_parts(icons, capacity) }
    };
    valid_timer_cells(icons, count as usize, owner, zone)
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
struct Flash {
    start: u64,
    active: bool,
}

#[repr(C)]
#[derive(Default)]
pub struct CooldownHighlights {
    previous: CooldownFrame,
    flashes: [Flash; 16],
}

impl CooldownHighlights {
    pub fn reset(&mut self) {
        *self = Self::default();
    }

    pub fn update(&mut self, frame: &CooldownFrame, now: u64, enabled: bool) {
        if !valid_timer_frame(frame) {
            self.reset();
            return;
        }
        let mut next = [Flash::default(); 16];
        if enabled && frame.owner == self.previous.owner && frame.zone == self.previous.zone {
            for i in 0..frame.count as usize {
                let Some(&icon) = frame.icons.get(i) else {
                    continue;
                };
                if icon.ticks != 0 {
                    continue;
                }
                for j in 0..self.previous.count as usize {
                    let Some(&old) = self.previous.icons.get(j) else {
                        break;
                    };
                    if icon.control == old.control && icon.source == old.source {
                        let flash = if old.ticks != 0 {
                            Flash {
                                start: now,
                                active: true,
                            }
                        } else if let Some(&prior) = self.flashes.get(j) {
                            prior
                        } else {
                            break;
                        };
                        if let Some(slot) = next.get_mut(i) {
                            *slot = flash;
                        }
                        break;
                    }
                }
            }
        }
        self.previous = *frame;
        self.flashes = next;
    }

    pub fn strength(&self, index: u32, now: u64) -> f32 {
        let i = index as usize;
        // previous.count never exceeds the flash array, but stay panic-free.
        if i >= self.previous.count as usize {
            return 0.0;
        }
        let Some(&flash) = self.flashes.get(i) else {
            return 0.0;
        };
        if !flash.active || now < flash.start {
            return 0.0;
        }
        let elapsed = now - flash.start;
        if elapsed >= 1350 {
            return 0.0;
        }
        let phase = (elapsed % 450) as u32;
        if phase >= 350 {
            return 0.0;
        }
        if phase < 100 {
            0.55 + 0.45 * phase as f32 / 100.0
        } else {
            (350 - phase) as f32 / 250.0
        }
    }
}

#[no_mangle]
pub extern "C" fn dr_cooldown_reset(highlights: &mut CooldownHighlights) {
    highlights.reset();
}

#[no_mangle]
pub extern "C" fn dr_cooldown_update(
    highlights: &mut CooldownHighlights,
    frame: &CooldownFrame,
    now: u64,
    enabled: bool,
) {
    highlights.update(frame, now, enabled);
}

#[no_mangle]
pub extern "C" fn dr_cooldown_strength(
    highlights: &CooldownHighlights,
    index: u32,
    now: u64,
) -> f32 {
    highlights.strength(index, now)
}

fn write_u32(out: &mut [u8], mut pos: usize, mut value: u32) -> usize {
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
        let (Some(dst), Some(src)) = (out.get_mut(pos), digits.get(n)) else {
            break;
        };
        *dst = *src;
        pos += 1;
    }
    pos
}

fn format_cooldown(ticks: u32, tenths: bool, out: &mut [u8; 16]) -> usize {
    if ticks == 0 {
        return 0;
    }
    let seconds = (ticks as u64).div_ceil(30) as u32;
    if tenths && ticks < 300 {
        let value = ticks.div_ceil(3);
        let mut pos = write_u32(out, 0, value / 10);
        if let Some(slot) = out.get_mut(pos) {
            *slot = b'.';
        }
        pos += 1;
        write_u32(out, pos, value % 10)
    } else if seconds >= 100 {
        let pos = write_u32(out, 0, seconds.div_ceil(60));
        if let Some(slot) = out.get_mut(pos) {
            *slot = b'm';
        }
        pos + 1
    } else {
        write_u32(out, 0, seconds)
    }
}

/// Writes the cooldown text (without a NUL terminator) into `out` and returns
/// its length. Returns 0 for `ticks == 0` (empty text), when `out` is too
/// small, or when `out` is null while text needs to be written; in those
/// cases nothing is written.
#[no_mangle]
pub unsafe extern "C" fn dr_format_cooldown(
    ticks: u32,
    tenths: bool,
    out: *mut u8,
    capacity: usize,
) -> usize {
    let mut text = [0u8; 16];
    let len = format_cooldown(ticks, tenths, &mut text);
    if len == 0 || capacity < len || out.is_null() {
        return 0;
    }
    unsafe { core::ptr::copy_nonoverlapping(text.as_ptr(), out, len) };
    len
}

#[cfg(test)]
mod tests {
    use super::*;

    fn icon(ticks: u32, control: u32, source: u32) -> TimerIcon {
        TimerIcon {
            x: 0.1,
            y: 0.1,
            width: 0.2,
            height: 0.2,
            opacity: 1.0,
            ticks,
            control,
            source,
            alignment: 0,
        }
    }

    fn frame(icons: &[(u32, u32, u32)]) -> CooldownFrame {
        let mut frame = CooldownFrame {
            owner: 7,
            zone: 9,
            count: icons.len() as u32,
            ..Default::default()
        };
        for (i, &(ticks, control, source)) in icons.iter().enumerate() {
            frame.icons[i] = icon(ticks, control, source);
        }
        frame
    }

    #[test]
    fn layout_sizes_match_cpp() {
        assert_eq!(core::mem::size_of::<TimerIcon>(), 36);
        assert_eq!(core::mem::size_of::<CooldownFrame>(), 16 * 36 + 12);
        assert_eq!(core::mem::size_of::<EffectFrame>(), 64 * 36 + 12);
        assert_eq!(core::mem::size_of::<TimerTextStyle>(), 8);
    }

    #[test]
    fn style_thresholds() {
        let mut style = TimerTextStyle::default();
        dr_timer_style(0, &mut style);
        assert_eq!(
            style,
            TimerTextStyle {
                red: 239,
                green: 230,
                blue: 207,
                scale: 0.54
            }
        );
        dr_timer_style(1, &mut style);
        assert_eq!(style.red, 255);
        dr_timer_style(89, &mut style);
        assert_eq!(style.red, 255);
        dr_timer_style(90, &mut style);
        assert_eq!(style.red, 251);
        dr_timer_style(299, &mut style);
        assert_eq!(style.red, 251);
        dr_timer_style(300, &mut style);
        assert_eq!(style.red, 239);
        dr_timer_style(u32::MAX, &mut style);
        assert_eq!(style.scale, 0.54);
    }

    #[test]
    fn cooldown_text() {
        let mut out = [0u8; 16];
        let mut text = |ticks, tenths| {
            let len = format_cooldown(ticks, tenths, &mut out);
            core::str::from_utf8(&out[..len]).unwrap().to_string()
        };
        assert_eq!(text(0, false), "");
        assert_eq!(text(0, true), "");
        assert_eq!(text(1, true), "0.1");
        assert_eq!(text(3, true), "0.1");
        assert_eq!(text(30, true), "1.0");
        assert_eq!(text(299, true), "10.0");
        assert_eq!(text(300, true), "10");
        assert_eq!(text(30, false), "1");
        assert_eq!(text(2970, false), "99");
        assert_eq!(text(2971, false), "2m");
        assert_eq!(text(u32::MAX, false), "2386093m");
        assert_eq!(text(u32::MAX, true), "2386093m");
    }

    #[test]
    fn format_cooldown_buffer_contract() {
        let mut out = [0u8; 16];
        // Too small: nothing written, returns 0.
        let len = unsafe { dr_format_cooldown(2971, false, out.as_mut_ptr(), 1) }; // "2m"
        assert_eq!(len, 0);
        assert_eq!(out[0], 0);
        // Exact fit.
        let len = unsafe { dr_format_cooldown(30, false, out.as_mut_ptr(), 16) };
        assert_eq!(len, 1);
        assert_eq!(&out[..1], b"1");
        // Zero ticks: empty text.
        assert_eq!(
            unsafe { dr_format_cooldown(0, false, out.as_mut_ptr(), 16) },
            0
        );
        // Null output is rejected when text must be written, but allowed for
        // empty text.
        assert_eq!(
            unsafe { dr_format_cooldown(30, false, core::ptr::null_mut(), 16) },
            0
        );
        assert_eq!(
            unsafe { dr_format_cooldown(0, false, core::ptr::null_mut(), 0) },
            0
        );
    }

    #[test]
    fn timer_frame_validation() {
        assert!(dr_valid_cooldown_frame(&frame(&[(30, 1, 1)])));
        assert!(dr_valid_cooldown_frame(&CooldownFrame::default()));
        // count above capacity.
        let mut f = frame(&[(30, 1, 1)]);
        f.count = 17;
        assert!(!dr_valid_cooldown_frame(&f));
        // count without owner/zone.
        let mut f = frame(&[(30, 1, 1)]);
        f.owner = 0;
        assert!(!dr_valid_cooldown_frame(&f));
        let mut f = frame(&[(30, 1, 1)]);
        f.zone = 0;
        assert!(!dr_valid_cooldown_frame(&f));
        // Duplicate control ids.
        assert!(!dr_valid_cooldown_frame(&frame(&[(30, 1, 1), (0, 1, 2)])));
        // Distinct controls are fine.
        assert!(dr_valid_cooldown_frame(&frame(&[(30, 1, 1), (0, 2, 1)])));
        // Geometry violations.
        let mut f = frame(&[(30, 1, 1)]);
        f.icons[0].x = -0.1;
        assert!(!dr_valid_cooldown_frame(&f));
        let mut f = frame(&[(30, 1, 1)]);
        f.icons[0].width = 0.0;
        assert!(!dr_valid_cooldown_frame(&f));
        let mut f = frame(&[(30, 1, 1)]);
        f.icons[0].x = 0.9;
        f.icons[0].width = 0.2;
        assert!(!dr_valid_cooldown_frame(&f));
        let mut f = frame(&[(30, 1, 1)]);
        f.icons[0].opacity = 0.0;
        assert!(!dr_valid_cooldown_frame(&f));
        let mut f = frame(&[(30, 1, 1)]);
        f.icons[0].opacity = f32::NAN;
        assert!(!dr_valid_cooldown_frame(&f));
        let mut f = frame(&[(30, 1, 1)]);
        f.icons[0].control = 0;
        assert!(!dr_valid_cooldown_frame(&f));
        let mut f = frame(&[(30, 1, 1)]);
        f.icons[0].source = 0;
        assert!(!dr_valid_cooldown_frame(&f));
        let mut f = frame(&[(30, 1, 1)]);
        f.icons[0].alignment = 3;
        assert!(!dr_valid_cooldown_frame(&f));
        // Effect frames use the same rules with a larger capacity.
        let mut e = EffectFrame {
            owner: 1,
            zone: 1,
            count: 64,
            ..Default::default()
        };
        for (i, slot) in e.icons.iter_mut().enumerate() {
            *slot = icon(0, i as u32 + 1, 1);
        }
        assert!(dr_valid_effect_frame(&e));
        e.count = 65;
        assert!(!dr_valid_effect_frame(&e));
    }

    #[test]
    fn highlight_state_machine() {
        let mut h = CooldownHighlights::default();
        // Icon with remaining ticks: no flash is started.
        h.update(&frame(&[(30, 1, 1)]), 1000, true);
        assert_eq!(h.strength(0, 1000), 0.0);
        // Icon expires while the frame stays in the same area: flash starts.
        h.update(&frame(&[(0, 1, 1)]), 2000, true);
        assert_eq!(h.strength(0, 1999), 0.0); // before the flash
        assert_eq!(h.strength(0, 2000), 0.55);
        assert_eq!(h.strength(0, 2050), 0.775);
        assert_eq!(h.strength(0, 2100), 1.0);
        assert_eq!(h.strength(0, 2349), 0.004);
        assert_eq!(h.strength(0, 2350), 0.0); // phase >= 350
        assert_eq!(h.strength(0, 3349), 0.0); // phase 449
        assert_eq!(h.strength(0, 3350), 0.0); // elapsed >= 1350
        assert_eq!(h.strength(1, 2000), 0.0); // out of range
                                              // A still-ticking icon keeps the previous flash state.
        h.update(&frame(&[(30, 1, 1)]), 4000, true);
        h.update(&frame(&[(0, 1, 1)]), 5000, true);
        assert!(h.strength(0, 5000) > 0.0);
        // Leaving the area or disabling clears the flashes.
        let mut other = frame(&[(0, 1, 1)]);
        other.zone = 10;
        h.update(&other, 6000, true);
        assert_eq!(h.strength(0, 6000), 0.0);
        h.update(&frame(&[(0, 1, 1)]), 7000, true);
        h.update(&frame(&[(0, 1, 1)]), 8000, false);
        assert_eq!(h.strength(0, 8000), 0.0);
        // Invalid frames reset the whole state.
        h.update(&frame(&[(0, 1, 1)]), 9000, true);
        let mut invalid = frame(&[(0, 1, 1)]);
        invalid.icons[0].control = 0;
        h.update(&invalid, 10000, true);
        assert_eq!(h.strength(0, 10000), 0.0);
        assert_eq!(h.previous.count, 0);
    }
}
