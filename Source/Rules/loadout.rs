// Bit i represents column i. Return a row-major index or -1 for no space.
#[no_mangle]
pub extern "C" fn dr_space(rows: &[u32; 32], width: u32, height: u32, w: u32, h: u32) -> i32 {
    if width > 32 || height > 32 || w == 0 || h == 0 || w > width || h > height {
        return -1;
    }
    let mask = u32::MAX >> (32 - w);
    for y in 0..=height - h {
        let mut used = 0;
        for v in rows.iter().skip(y as usize).take(h as usize) {
            used |= *v;
        }
        for x in 0..=width - w {
            if used & (mask << x) == 0 {
                return (y * width + x) as i32;
            }
        }
    }
    -1
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Bag {
    id: i32,
    width: u32,
    height: u32,
    bank: u32,
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Position {
    bag: i32,
    x: u32,
    y: u32,
    slot: i32,
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Item {
    at: Position,
    width: u32,
    height: u32,
    two_handed: u32,
    return_to: i32,
}
#[repr(C)]
pub struct Step {
    index: i32,
    slot: i32,
    source: Position,
    destination: Position,
}
struct Plan<'a> {
    bags: &'a [Bag],
    steps: &'a mut [Step],
    count: usize,
}

fn equipped(items: &[Item], slot: i32) -> Option<usize> {
    items.iter().position(|i| i.at.slot == slot)
}
fn space(bags: &[Bag], items: &[Item], item: Item, preferred: Option<i32>) -> Option<Position> {
    for pass in 0..if preferred.is_some() { 2 } else { 1 } {
        for (b, bag) in bags.iter().enumerate() {
            if (bag.bank != 0) != preferred.is_some()
                || preferred.is_some_and(|id| (bag.id == id) != (pass == 0))
            {
                continue;
            }
            let mut rows = [0; 32];
            for other in items
                .iter()
                .filter(|v| v.at.bag == b as i32 && v.at.slot < 0)
            {
                let mask = (u32::MAX >> (32 - other.width)) << other.at.x;
                for row in rows
                    .iter_mut()
                    .skip(other.at.y as usize)
                    .take(other.height as usize)
                {
                    *row |= mask;
                }
            }
            let cell = dr_space(&rows, bag.width, bag.height, item.width, item.height);
            if cell >= 0 && bag.width != 0 {
                return Some(Position {
                    bag: b as i32,
                    x: cell as u32 % bag.width,
                    y: cell as u32 / bag.width,
                    slot: -1,
                });
            }
        }
    }
    None
}
impl Plan<'_> {
    fn record(
        &mut self,
        index: usize,
        slot: i32,
        source: Position,
        destination: Position,
    ) -> Option<()> {
        *self.steps.get_mut(self.count)? = Step {
            index: index as i32,
            slot,
            source,
            destination,
        };
        self.count += 1;
        Some(())
    }
    fn store(&mut self, items: &mut [Item]) -> Option<()> {
        for i in 0..items.len() {
            let item = *items.get(i)?;
            if item.return_to < 0 || item.at.bag < 0 {
                continue;
            }
            if let Some(place) = space(self.bags, items, item, Some(item.return_to)) {
                self.record(i, -1, item.at, place)?;
                let moved = items.get_mut(i)?;
                moved.at = place;
                moved.return_to = -1;
            }
        }
        Some(())
    }
    fn equip(&mut self, items: &mut [Item], index: usize, slot: i32) -> Option<()> {
        let target = *items.get(index)?;
        let current = equipped(items, slot);
        let extra = match slot {
            0 if target.two_handed != 0 => equipped(items, 1),
            1 => items
                .iter()
                .position(|i| i.at.slot == 0 && i.two_handed != 0),
            _ => None,
        };
        // Visit displaced items by original index, including an equipped replacement.
        for i in 0..items.len() {
            if Some(i) != current && Some(i) != extra && !(i == index && target.at.slot >= 0) {
                continue;
            }
            let old = *items.get(i)?;
            let place = space(self.bags, items, old, None)?;
            self.record(i, old.at.slot, old.at, place)?;
            items.get_mut(i)?.at = place;
            self.store(items)?;
        }
        let item = *items.get(index)?;
        items.get_mut(index)?.at.bag = -1;
        let recovery = space(self.bags, items, item, None)?;
        self.record(index, slot, item.at, recovery)?;
        items.get_mut(index)?.at = Position {
            bag: -1,
            x: 0,
            y: 0,
            slot,
        };
        self.store(items)
    }
}
// Caller owns all buffers. Work and scratch are disjoint arrays of count items.
// Nonnegative results are step counts. A failed trial never changes committed state.
#[no_mangle]
pub unsafe extern "C" fn dr_loadout(
    bags: *const Bag,
    bag_count: usize,
    work: *mut Item,
    scratch: *mut Item,
    count: usize,
    wanted: &[i32; 10],
    steps: *mut Step,
    capacity: usize,
) -> i32 {
    if count == 0 || count > 2048 || !(1..=16).contains(&bag_count) {
        return -3;
    }
    let bags = unsafe { core::slice::from_raw_parts(bags, bag_count) };
    let work = unsafe { core::slice::from_raw_parts_mut(work, count) };
    let scratch = unsafe { core::slice::from_raw_parts_mut(scratch, count) };
    let steps = unsafe { core::slice::from_raw_parts_mut(steps, capacity) };
    let mut plan = Plan {
        bags,
        steps,
        count: 0,
    };
    if plan.store(work).is_none() {
        return -3;
    }
    for _ in 0..wanted.len() {
        let mut pending = false;
        let mut advanced = false;
        for (slot, &index) in wanted.iter().enumerate() {
            if index < 0 {
                continue;
            }
            let Some(item) = work.get(index as usize) else {
                return -3;
            };
            if item.at.slot == slot as i32 {
                continue;
            }
            pending = true;
            let checkpoint = plan.count;
            for (dst, src) in scratch.iter_mut().zip(work.iter()) {
                *dst = *src;
            }
            if plan.equip(scratch, index as usize, slot as i32).is_some() {
                for (dst, src) in work.iter_mut().zip(scratch.iter()) {
                    *dst = *src;
                }
                advanced = true;
                break;
            }
            plan.count = checkpoint;
        }
        if !pending {
            break;
        }
        if !advanced {
            return -1;
        }
    }
    if plan.store(work).is_none() {
        return -3;
    }
    if work.iter().any(|i| i.return_to >= 0) {
        return -2;
    }
    plan.count as i32
}
