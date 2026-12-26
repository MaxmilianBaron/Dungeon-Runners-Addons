#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Range {
    low: u32,
    high: u32,
}
impl Range {
    fn intersect(&mut self, r: Range) {
        self.low = self.low.max(r.low);
        self.high = self.high.min(r.high);
    }
}
#[repr(C)]
pub struct Roll {
    range: Range,
    block: [i32; 3],
}
#[repr(C)]
pub struct Slot {
    options: *const Roll,
    count: usize,
}
impl Slot {
    fn options(&self) -> &[Roll] {
        if self.count == 0 {
            return &[];
        }
        // Catalog arrays are immutable throughout the query.
        unsafe { core::slice::from_raw_parts(self.options, self.count) }
    }
    fn selected(&self, choice: u32) -> Option<&Roll> {
        self.options().get(choice.wrapping_sub(1) as usize)
    }
}
fn compatible(mut range: Range, slots: &[Slot; 6], chosen: &[u32; 6]) -> bool {
    for (slot, &choice) in slots.iter().zip(chosen) {
        if choice == 0 {
            continue;
        }
        let Some(roll) = slot.selected(choice) else {
            return false;
        };
        range.intersect(roll.range);
    }
    range.low <= range.high
}
#[no_mangle]
pub extern "C" fn dr_compatible(range: Range, slots: &[Slot; 6], chosen: &[u32; 6]) -> bool {
    compatible(range, slots, chosen)
}
#[no_mangle]
pub extern "C" fn dr_block_range(
    range: Range,
    slots: &[Slot; 6],
    chosen: &[u32; 6],
    fixed: &[i32; 3],
    tier: u32,
    minimum: &mut i32,
    maximum: &mut i32,
) {
    *minimum = i32::MAX;
    *maximum = i32::MIN;
    for (level, &base) in fixed.iter().enumerate() {
        if tier != 0 && tier != level as u32 + 1 {
            continue;
        }
        let (mut first, mut last) = (base, base);
        for (i, (slot, &choice)) in slots.iter().zip(chosen).enumerate() {
            if slot.count == 0 {
                break;
            }
            if let Some(selected) = slot.selected(choice) {
                let amount = selected.block.get(level).copied().unwrap_or_default();
                first += amount;
                last += amount;
                continue;
            }
            let (mut low, mut high) = (i32::MAX, i32::MIN);
            let mut candidate = *chosen;
            for (j, roll) in slot.options().iter().enumerate() {
                if let Some(entry) = candidate.get_mut(i) {
                    *entry = j as u32 + 1;
                }
                if !compatible(range, slots, &candidate) {
                    continue;
                }
                let amount = roll.block.get(level).copied().unwrap_or_default();
                low = low.min(amount);
                high = high.max(amount);
            }
            if low <= high {
                first += low;
                last += high
            }
        }
        *minimum = first.min(*minimum);
        *maximum = last.max(*maximum);
    }
}
