#[no_mangle]
pub extern "C" fn dr_bank_category(slot: u32) -> u32 {
    match slot {
        3 | 4 => 1,
        1 => 2,
        11 => 3,
        10 => 4,
        2 | 5..=8 => 5,
        _ => 6,
    }
}
#[no_mangle]
pub extern "C" fn dr_equipment_order(slot: u32) -> u32 {
    match slot {
        5 => 0,
        6 => 1,
        8 => 2,
        2 => 3,
        7 => 4,
        _ => slot.wrapping_add(5),
    }
}
// The caller supplies exactly stride * rows cells, both dimensions in 1..=32.
#[no_mangle]
pub unsafe extern "C" fn dr_fits(
    cells: *const i32,
    stride: u32,
    rows: u32,
    x: u32,
    y: u32,
    w: u32,
    h: u32,
    ignore: i32,
) -> bool {
    if stride > 32 || rows > 32 || w > stride || h > rows || x > stride - w || y > rows - h {
        return false;
    }
    for row in y..y + h {
        for col in x..x + w {
            let id = unsafe { *cells.add((row * stride + col) as usize) };
            if id != -1 && id != ignore {
                return false;
            }
        }
    }
    true
}
#[repr(C)]
#[derive(Default, Copy, Clone)]
pub struct Piece {
    width: u32,
    height: u32,
    x: u32,
    y: u32,
}
// The first two equipment slots occupy the left column. Missing pieces have zero dimensions.
#[no_mangle]
pub extern "C" fn dr_armor_layout(pieces: &mut [Piece; 5], width: &mut u32, height: &mut u32) {
    let left = pieces[0].width.max(pieces[1].width);
    let mut right = 0;
    let mut a = 0u32;
    let mut b = 0u32;
    for (i, piece) in pieces.iter_mut().enumerate() {
        if i < 2 {
            piece.x = 0;
            piece.y = a;
            a = a.wrapping_add(piece.height);
        } else {
            right = right.max(piece.width);
            piece.x = left;
            piece.y = b;
            b = b.wrapping_add(piece.height);
        }
    }
    *width = left.wrapping_add(right);
    *height = a.max(b);
}
#[repr(C)]
#[derive(Clone, Copy, PartialEq, Eq)]
pub struct Shape {
    pub(super) w: u32,
    pub(super) h: u32,
}
#[repr(C)]
pub struct Search {
    pub(super) page: Shape,
    pub(super) item: Shape,
    pub(super) excluded: Shape,
    pub(super) x: u32,
    pub(super) y: u32,
}
// Select the first minimum in row-major order. Score the placements lost by
// occupying this rectangle, weighting large shapes by the cube of their area.
#[no_mangle]
pub unsafe extern "C" fn dr_bank_scratch(
    cells: *const i32,
    search: &Search,
    shapes: *const Shape,
    count: usize,
    best: &mut u64,
) -> i32 {
    let Search {
        page,
        item,
        excluded,
        x: ex,
        y: ey,
    } = *search;
    let shapes = unsafe { core::slice::from_raw_parts(shapes, count) };
    let fits = |x, y, d: Shape| unsafe { dr_fits(cells, page.w, page.h, x, y, d.w, d.h, -1) };
    let mut result = -1;
    for y in 0..page.h {
        'candidate: for x in 0..page.w {
            if x < ex + excluded.w && x + item.w > ex && y < ey + excluded.h && y + item.h > ey {
                continue;
            }
            if !fits(x, y, item) {
                continue;
            }
            let mut score = 0u64;
            for &shape in shapes {
                let area = shape.w * shape.h;
                let penalty = (area * area * area) as u64;
                for py in (y + 1).saturating_sub(shape.h)..y + item.h {
                    for px in (x + 1).saturating_sub(shape.w)..x + item.w {
                        if fits(px, py, shape) {
                            score += penalty;
                            if score >= *best {
                                continue 'candidate;
                            }
                        }
                    }
                }
            }
            if score < *best {
                *best = score;
                result = (y * page.w + x) as i32;
                if score == 0 {
                    return result;
                }
            }
        }
    }
    result
}
