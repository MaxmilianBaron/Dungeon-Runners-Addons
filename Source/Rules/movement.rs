use super::bank::{dr_bank_scratch, Search, Shape};
use core::slice;
#[repr(C)]
#[derive(Clone, Copy, PartialEq, Eq, Default)]
pub struct Pos {
    page: i32,
    x: u32,
    y: u32,
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Item {
    at: Pos,
    goal: Pos,
    size: Shape,
}
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Movement {
    index: usize,
    from: Pos,
    to: Pos,
}
#[derive(Clone, Copy, PartialEq, Eq)]
struct Region {
    p: Pos,
    size: Shape,
}
impl Region {
    fn overlaps(self, p: Pos, s: Shape) -> bool {
        let a = self.p;
        a.page == p.page
            && a.x < p.x + s.w
            && p.x < a.x + self.size.w
            && a.y < p.y + s.h
            && p.y < a.y + self.size.h
    }
}
impl Shape {
    fn area(self) -> u32 {
        self.w * self.h
    }
}
#[derive(Clone, Copy, Default)]
struct Page {
    offset: usize,
    w: u32,
    h: u32,
}
impl Page {
    fn positions(self, page: usize) -> impl Iterator<Item = Pos> {
        (0..self.h).flat_map(move |y| {
            (0..self.w).map(move |x| Pos {
                page: page as i32,
                x,
                y,
            })
        })
    }
    fn contains(self, p: Pos, s: Shape) -> bool {
        p.x <= self.w && p.y <= self.h && s.w <= self.w - p.x && s.h <= self.h - p.y
    }
    fn cells(self, p: Pos, s: Shape) -> impl Iterator<Item = usize> {
        (p.y..p.y + s.h).flat_map(move |y| {
            (p.x..p.x + s.w).map(move |x| self.offset + (y * self.w + x) as usize)
        })
    }
}
// Storage is zero-initialized by the host. Zero is valid for all fields, including boolean flags.
#[repr(C)]
pub struct Workspace {
    grid: [i32; 4096],
    goal: [i32; 4096],
    blockers: [usize; 1024],
    shapes: [Shape; 1024],
    prepared: [Region; 1024],
    regions: [Candidate; 4096],
}
#[derive(Clone, Copy)]
struct Candidate {
    key: (bool, u32, usize, i32, u32, u32),
}
#[no_mangle]
pub extern "C" fn dr_bank_bytes() -> usize {
    core::mem::size_of::<Workspace>()
}
struct Plan<'a> {
    items: &'a mut [Item],
    pages: &'a [Page],
    order: &'a [usize],
    moves: &'a mut [Movement],
    used: usize,
    buffer: Option<Region>,
    prepared: usize,
    budget: usize,
    ws: &'a mut Workspace,
}
impl Plan<'_> {
    fn fits(&self, p: Pos, size: Shape, ignore: i32) -> bool {
        let Some(page) = self.pages.get(p.page as usize) else {
            return false;
        };
        page.contains(p, size)
            && page.cells(p, size).all(|k| {
                self.ws
                    .grid
                    .get(k)
                    .is_some_and(|&id| id < 0 || id == ignore)
            })
    }
    fn place(&mut self, i: usize, p: Pos) -> Option<()> {
        let item = self.items.get_mut(i)?;
        for k in self
            .pages
            .get(item.at.page as usize)?
            .cells(item.at, item.size)
        {
            *self.ws.grid.get_mut(k)? = -1;
        }
        for k in self.pages.get(p.page as usize)?.cells(p, item.size) {
            *self.ws.grid.get_mut(k)? = i as i32;
        }
        item.at = p;
        Some(())
    }
    fn push(&mut self, i: usize, p: Pos) -> Option<()> {
        let item = *self.items.get(i)?;
        if !self.fits(p, item.size, i as i32) {
            return None;
        }
        *self.moves.get_mut(self.used)? = Movement {
            index: i,
            from: item.at,
            to: p,
        };
        self.used += 1;
        self.place(i, p)?;
        if self
            .buffer
            .is_some_and(|r| r.overlaps(p, item.size) && item.size.area() >= r.size.area())
        {
            self.buffer = None
        }
        Some(())
    }
    fn rollback(&mut self, mark: usize, buffer: Option<Region>) -> Option<()> {
        while self.used > mark {
            self.used -= 1;
            let m = *self.moves.get(self.used)?;
            self.place(m.index, m.from)?;
        }
        self.buffer = buffer;
        Some(())
    }
    fn held(&self, item: Item) -> bool {
        self.buffer
            .is_some_and(|r| r.overlaps(item.goal, item.size) && item.size.area() < r.size.area())
    }
    fn collisions(&mut self, p: Pos, s: Shape, ignore: i32, by_area: bool) -> Option<usize> {
        let page = self.pages.get(p.page as usize)?;
        if !page.contains(p, s) {
            return None;
        }
        let mut count = 0;
        for k in page.cells(p, s) {
            let id = *self.ws.grid.get(k)?;
            if id < 0 || id == ignore || self.ws.blockers.get(..count)?.contains(&(id as usize)) {
                continue;
            }
            let mut j = count;
            while by_area && j > 0 {
                let prev = *self.ws.blockers.get(j - 1)?;
                if self.items.get(prev)?.size.area() >= self.items.get(id as usize)?.size.area() {
                    break;
                }
                *self.ws.blockers.get_mut(j)? = prev;
                j -= 1;
            }
            *self.ws.blockers.get_mut(j)? = id as usize;
            count += 1;
        }
        Some(count)
    }
    fn shapes(&mut self, selected: bool) -> Option<usize> {
        let mut n = 0;
        for (i, item) in self.items.iter().enumerate() {
            if item.at == item.goal || (selected && !self.order.contains(&i)) {
                continue;
            }
            let s = item.size;
            if self.ws.shapes.get(..n)?.contains(&s) {
                continue;
            }
            let mut j = n;
            while j > 0 {
                let prior = *self.ws.shapes.get(j - 1)?;
                if (prior.w, prior.h) > (s.w, s.h) {
                    break;
                }
                *self.ws.shapes.get_mut(j)? = prior;
                j -= 1;
            }
            *self.ws.shapes.get_mut(j)? = s;
            n += 1;
        }
        Some(n)
    }
    fn scratch(&mut self, block: Item, desired: Item) -> Option<Pos> {
        let count = self.shapes(false)?;
        let mut best = u64::MAX;
        let mut result = None;
        for (i, page) in self.pages.iter().enumerate() {
            if best == 0 {
                break;
            }
            let excluded = if i as i32 == desired.goal.page {
                desired.size
            } else {
                Shape { w: 0, h: 0 }
            };
            let search = Search {
                page: Shape {
                    w: page.w,
                    h: page.h,
                },
                item: block.size,
                excluded,
                x: if excluded.w == 0 { 0 } else { desired.goal.x },
                y: desired.goal.y,
            };
            let cells = self.ws.grid.get(page.offset..)?;
            let cell = unsafe {
                dr_bank_scratch(
                    cells.as_ptr(),
                    &search,
                    self.ws.shapes.as_ptr(),
                    count,
                    &mut best,
                )
            };
            if cell >= 0 && page.w > 0 {
                result = Some(Pos {
                    page: i as i32,
                    x: cell as u32 % page.w,
                    y: cell as u32 / page.w,
                })
            }
        }
        result
    }
    fn clear_goal(&mut self, i: usize) -> Result<bool, i32> {
        let desired = *self.items.get(i).ok_or(-1)?;
        let n = self
            .collisions(desired.goal, desired.size, i as i32, true)
            .ok_or(-1)?;
        for j in 0..n {
            let b = *self.ws.blockers.get(j).ok_or(-1)?;
            let item = *self.items.get(b).ok_or(-1)?;
            if item.goal != item.at
                && !self.held(item)
                && self.fits(item.goal, item.size, -1)
                && self.push(b, item.goal).is_some()
            {
                continue;
            }
            for page in self.pages {
                self.budget = self
                    .budget
                    .checked_sub((page.w * page.h) as usize)
                    .ok_or(-2)?;
            }
            let Some(scratch) = self.scratch(item, desired) else {
                return Ok(false);
            };
            if self.push(b, scratch).is_none() {
                return Ok(false);
            }
        }
        self.push(i, desired.goal).ok_or(-3)?;
        Ok(true)
    }
    fn evacuate(&mut self, region: Region) -> Option<()> {
        let n = self.collisions(region.p, region.size, -1, false)?;
        for j in 0..n {
            let i = *self.ws.blockers.get(j)?;
            let item = *self.items.get(i)?;
            let mut placed = false;
            'search: for (idx, page) in self.pages.iter().copied().enumerate() {
                for dest in page.positions(idx) {
                    self.budget = self.budget.checked_sub(1)?;
                    if !region.overlaps(dest, item.size)
                        && self.fits(dest, item.size, -1)
                        && self.push(i, dest).is_some()
                    {
                        placed = true;
                        break 'search;
                    }
                }
            }
            if !placed {
                return None;
            }
        }
        Some(())
    }
    fn consolidate(&mut self) -> Option<()> {
        for k in 0..self.shapes(true)? {
            let size = *self.ws.shapes.get(k)?;
            let mut count = 0;
            for (i, page) in self.pages.iter().copied().enumerate() {
                'region: for p in page.positions(i) {
                    self.budget = self.budget.checked_sub(1)?;
                    if !page.contains(p, size)
                        || self
                            .ws
                            .prepared
                            .get(..self.prepared)?
                            .contains(&Region { p, size })
                    {
                        continue;
                    }
                    let n = self.collisions(p, size, -1, false)?;
                    if n == 0 {
                        continue;
                    }
                    let mut area = 0;
                    for &b in self.ws.blockers.get(..n)? {
                        let a = self.items.get(b)?.size.area();
                        if a >= size.area() || !self.order.contains(&b) {
                            continue 'region;
                        }
                        area += a;
                    }
                    let occupied = page
                        .cells(p, size)
                        .any(|j| self.ws.goal.get(j).is_some_and(|&id| id >= 0));
                    *self.ws.regions.get_mut(count)? = Candidate {
                        key: (occupied, area, n, p.page, p.y, p.x),
                    };
                    count += 1;
                }
            }
            // Select in the same order as the original tuple sort. Most searches succeed on the first candidate.
            for j in 0..count {
                let remaining = self.ws.regions.get_mut(j..count)?;
                let best = remaining.iter().min_by_key(|r| r.key)?.key;
                let first = remaining.first()?.key;
                remaining.iter_mut().find(|r| r.key == best)?.key = first;
                let region = Region {
                    p: Pos {
                        page: best.3,
                        x: best.5,
                        y: best.4,
                    },
                    size,
                };
                let mark = self.used;
                let buffer = self.buffer;
                if self.evacuate(region).is_some() {
                    *self.ws.prepared.get_mut(self.prepared)? = region;
                    self.prepared += 1;
                    self.buffer = Some(region);
                    return Some(());
                }
                self.rollback(mark, buffer)?;
                if self.budget == 0 {
                    return None;
                }
            }
        }
        None
    }
    fn run(&mut self) -> Result<(), i32> {
        self.ws.grid.fill(-1);
        self.ws.goal.fill(-1);
        for (i, item) in self.items.iter().enumerate() {
            for (p, grid) in [(item.at, &mut self.ws.grid), (item.goal, &mut self.ws.goal)] {
                let page = self.pages.get(p.page as usize).ok_or(-1)?;
                if !page.contains(p, item.size) || item.size.w == 0 || item.size.h == 0 {
                    return Err(-1);
                }
                for k in page.cells(p, item.size) {
                    let cell = grid.get_mut(k).ok_or(-1)?;
                    if *cell != -1 {
                        return Err(-1);
                    }
                    *cell = i as i32;
                }
            }
        }
        for _ in 0..self.order.len() {
            if self.items.iter().all(|i| i.at == i.goal) {
                return Ok(());
            }
            let mut progress = false;
            for &i in self.order {
                let item = *self.items.get(i).ok_or(-1)?;
                if item.at == item.goal
                    || self.held(item)
                    || !self.fits(item.goal, item.size, i as i32)
                {
                    continue;
                }
                self.push(i, item.goal).ok_or(-3)?;
                progress = true;
            }
            if progress {
                continue;
            }
            for &i in self.order {
                let item = *self.items.get(i).ok_or(-1)?;
                if item.at == item.goal || self.held(item) {
                    continue;
                }
                let mark = self.used;
                let buffer = self.buffer;
                if self.clear_goal(i)? {
                    progress = true;
                    break;
                }
                self.rollback(mark, buffer).ok_or(-1)?;
            }
            if !progress {
                self.consolidate().ok_or(-4)?;
            }
        }
        if self.items.iter().all(|i| i.at == i.goal) {
            Ok(())
        } else {
            Err(-5)
        }
    }
}
// Host provides non-overlapping arrays and zeroed workspace of dr_bank_bytes() bytes.
#[no_mangle]
pub unsafe extern "C" fn dr_bank_plan(
    ws: &mut Workspace,
    dimensions: *const Shape,
    n: usize,
    items: *mut Item,
    len: usize,
    order: *const usize,
    selected: usize,
    moves: *mut Movement,
) -> i32 {
    if !(1..=16).contains(&n) || len > 1024 || selected > len {
        return -1;
    }
    if len == 0 {
        return 0;
    }
    let mut pages = [Page::default(); 16];
    let mut offset = 0;
    for (page, s) in pages
        .iter_mut()
        .zip(unsafe { slice::from_raw_parts(dimensions, n) })
    {
        if !(1..=32).contains(&s.w) || !(1..=32).contains(&s.h) {
            return -1;
        }
        *page = Page {
            offset,
            w: s.w,
            h: s.h,
        };
        offset += s.area() as usize;
    }
    if offset > 4096 {
        return -1;
    }
    let Some(pages) = pages.get(..n) else {
        return -1;
    };
    let mut plan = Plan {
        items: unsafe { slice::from_raw_parts_mut(items, len) },
        pages,
        order: if selected == 0 {
            &[]
        } else {
            unsafe { slice::from_raw_parts(order, selected) }
        },
        moves: unsafe { slice::from_raw_parts_mut(moves, 4096) },
        used: 0,
        prepared: 0,
        buffer: None,
        budget: 5_000_000,
        ws,
    };
    match plan.run() {
        Ok(()) => plan.used as i32,
        Err(code) => code,
    }
}
