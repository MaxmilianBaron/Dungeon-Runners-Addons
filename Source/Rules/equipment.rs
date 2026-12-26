use super::text::Text;

#[repr(C)]
pub struct Binding {
    key: Text,
    slot: u32,
}
#[repr(C)]
pub struct Choice {
    key: Text,
    slot: i32,
    kind: u32,
    two_handed: u32,
    allowed: u32,
}
#[repr(C)]
pub struct Goal {
    key: Text,
    kind: u32,
}
unsafe fn borrowed<'a, T>(p: *const T, n: usize) -> &'a [T] {
    if n == 0 {
        &[]
    } else {
        unsafe { core::slice::from_raw_parts(p, n) }
    }
}
// Missing slots and unavailable skills have distinct error codes so the UI can
// present the original localized labels. Only publish changes after full validation.
#[no_mangle]
pub unsafe extern "C" fn dr_hotbar(
    goal: *const Binding,
    n: usize,
    current: *const Binding,
    nc: usize,
    learned: *const Binding,
    nl: usize,
    changes: &mut u32,
) -> i32 {
    let (goal, current, learned) = unsafe {
        (
            borrowed(goal, n),
            borrowed(current, nc),
            borrowed(learned, nl),
        )
    };
    let mut mask = 0;
    for (i, binding) in goal.iter().enumerate() {
        let Some(existing) = current.iter().find(|c| c.slot == binding.slot) else {
            return -1;
        };
        let key = binding.key.bytes();
        if !key.is_empty()
            && learned
                .iter()
                .filter(|s| s.slot != 0 && s.key.bytes() == key)
                .take(2)
                .count()
                != 1
        {
            return i as i32 + 1;
        }
        if existing.key.bytes() != key {
            mask |= 1u32 << i;
        }
    }
    *changes = mask;
    0
}
// Reserve exact equipped matches first, then assign each remaining item at most once.
#[no_mangle]
pub unsafe extern "C" fn dr_select_gear(
    goal: &[Goal; 10],
    candidates: *const Choice,
    count: usize,
    wanted: &mut [i32; 10],
) -> i32 {
    let items = unsafe { borrowed(candidates, count) };
    wanted.fill(-1);
    for (i, (g, dst)) in goal.iter().zip(wanted.iter_mut()).enumerate() {
        if g.key.len == 0 {
            continue;
        }
        if let Some(j) = items
            .iter()
            .position(|v| v.slot == i as i32 && v.key.bytes() == g.key.bytes())
        {
            *dst = j as i32;
        }
    }
    for (i, g) in goal.iter().enumerate() {
        if g.key.len == 0 || wanted.get(i).is_some_and(|&j| j >= 0) {
            continue;
        }
        if let Some((j, v)) = items.iter().enumerate().find(|(j, v)| {
            (v.kind == g.kind || (i == 1 && v.kind == 10 && v.two_handed == 0))
                && !wanted.contains(&(*j as i32))
                && v.key.bytes() == g.key.bytes()
        }) {
            if v.allowed == 0 {
                return i as i32 + 1;
            }
            if let Some(dst) = wanted.get_mut(i) {
                *dst = j as i32;
            }
        }
    }
    0
}
