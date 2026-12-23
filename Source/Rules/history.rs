#[repr(C, packed)]
#[derive(Default, Copy, Clone)]
pub struct Critical {
    known: u32,
    total: u32,
    weapon: u32,
    magic: u32,
    weapon_hits: u32,
    magic_hits: u32,
    other: u32,
    reflected: u32,
}
#[no_mangle]
pub extern "C" fn dr_critical(c: &mut Critical, source: u8, reflected: bool, crit: bool) {
    c.known = c.known.wrapping_add(1);
    if reflected {
        c.reflected = c.reflected.wrapping_add(1);
        return;
    }
    match source {
        1 => c.weapon_hits = c.weapon_hits.wrapping_add(1),
        2 => c.magic_hits = c.magic_hits.wrapping_add(1),
        _ => c.other = c.other.wrapping_add(1),
    }
    if crit {
        c.total = c.total.wrapping_add(1);
        match source {
            1 => c.weapon = c.weapon.wrapping_add(1),
            2 => c.magic = c.magic.wrapping_add(1),
            _ => {}
        }
    }
}
#[repr(C, packed)]
#[derive(Default, Copy, Clone)]
pub struct HitValues {
    amount: u64,
    hits: u32,
    lowest: u32,
    highest: u32,
}
#[repr(C, packed)]
#[derive(Default)]
pub struct Statistics {
    normal: HitValues,
    critical: HitValues,
}
#[no_mangle]
pub extern "C" fn dr_record_hit(
    stats: &mut Statistics,
    damage: u32,
    critical: bool,
    reflected: bool,
) {
    let row = if critical && !reflected {
        &mut stats.critical
    } else {
        &mut stats.normal
    };
    if row.hits == 0 || damage < row.lowest {
        row.lowest = damage;
    }
    row.highest = row.highest.max(damage);
    row.amount = row.amount.wrapping_add(damage as u64);
    row.hits = row.hits.wrapping_add(1);
}
#[no_mangle]
pub extern "C" fn dr_valid_critical(c: &Critical, hits: u32) -> bool {
    let categorized =
        c.weapon_hits as u64 + c.magic_hits as u64 + c.other as u64 + c.reflected as u64;
    let assigned = c.weapon as u64 + c.magic as u64;
    c.known <= hits
        && c.total <= c.known
        && assigned <= c.total as u64
        && (categorized == 0
            || (categorized == c.known as u64
                && c.weapon <= c.weapon_hits
                && c.magic <= c.magic_hits
                && c.total as u64 - assigned <= c.other as u64))
}
fn valid(v: HitValues) -> bool {
    if v.hits == 0 {
        return v.amount == 0 && v.lowest == 0 && v.highest == 0;
    }
    v.lowest != 0
        && v.lowest <= v.highest
        && v.highest <= i32::MAX as u32
        && v.lowest as u64 * v.hits as u64 <= v.amount
        && v.amount <= v.highest as u64 * v.hits as u64
}
#[no_mangle]
pub extern "C" fn dr_valid_stats(s: &Statistics, c: &Critical, hits: u32, damage: f64) -> bool {
    let count = s.normal.hits as u64 + s.critical.hits as u64;
    if !valid(s.normal) || !valid(s.critical) || count > hits as u64 {
        return false;
    }
    if count == 0 {
        return true;
    }
    let recorded = s.normal.amount.wrapping_add(s.critical.amount) as f64 / 256.0;
    count == c.known as u64
        && s.critical.hits == c.total
        && recorded <= damage
        && (count != hits as u64 || recorded == damage)
}
#[no_mangle]
pub unsafe extern "C" fn dr_history_hash(seed: u32, bytes: *const u8, len: usize) -> u32 {
    if len == 0 {
        return seed;
    }
    unsafe { core::slice::from_raw_parts(bytes, len) }
        .iter()
        .fold(seed, |sum, &byte| {
            (sum ^ byte as u32).wrapping_mul(16777619)
        })
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn reflected_hits_do_not_count_as_crits() {
        let mut c = Critical::default();
        for s in 0..=2 {
            dr_critical(&mut c, s, true, true);
            dr_critical(&mut c, s, false, true);
        }
        assert_eq!(
            [
                c.known,
                c.total,
                c.weapon,
                c.magic,
                c.weapon_hits,
                c.magic_hits,
                c.other,
                c.reflected
            ],
            [6, 3, 1, 1, 1, 1, 1, 3]
        );
    }
}
