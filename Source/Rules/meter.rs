use super::history::{dr_valid_critical, dr_valid_stats, Critical, Statistics};
// Wire format shared with overlay_protocol.h. Lengths are checked before borrowing rows.
#[repr(C, packed)]
pub struct Player {
    id: u32,
    name: [u8; 64],
    damage: f64,
    dps: f64,
    hits: u32,
    skills: u32,
    first_skill: u32,
    targets: u32,
    first_target: u32,
    skill_loss: f64,
    skill_hits: u32,
    target_loss: f64,
    target_hits: u32,
    crit: Critical,
}
#[repr(C, packed)]
pub struct Pet {
    key: u64,
    row: Player,
}
#[repr(C, packed)]
pub struct Skill {
    name: [u8; 80],
    element: [u8; 16],
    component: [u8; 24],
    damage: f64,
    dps: f64,
    hits: u32,
    crit: Critical,
    key: u64,
    values: Statistics,
}
#[repr(C, packed)]
pub struct Target {
    id: u64,
    name: [u8; 64],
    damage: f64,
    dps: f64,
    hits: u32,
    first: u32,
    count: u32,
    loss: f64,
    lost_hits: u32,
}
#[repr(C, packed)]
pub struct Detail {
    skill: u32,
    damage: f64,
    hits: u32,
    crit: Critical,
    values: Statistics,
}
const _: () = {
    assert!(size_of::<Player>() == 160 && size_of::<Pet>() == 168);
    assert!(size_of::<Skill>() == 220 && size_of::<Target>() == 112 && size_of::<Detail>() == 88);
};
// Keep the standalone x86 object independent of the Rust runtime.
fn terminated(bytes: &[u8]) -> bool {
    for &b in bytes {
        if b == 0 {
            return true;
        }
    }
    false
}
fn number(v: f64) -> bool {
    (0.0..=1e15).contains(&v)
}
#[no_mangle]
pub extern "C" fn dr_player(p: &Player) -> bool {
    p.id != 0
        && terminated(&p.name)
        && dr_valid_critical(&p.crit, p.hits)
        && number(p.damage)
        && number(p.dps)
        && number(p.skill_loss)
        && number(p.target_loss)
        && p.skills <= 8192
        && p.targets <= 8192
}
fn stats(crit: &Critical, values: &Statistics, hits: u32, damage: f64) -> bool {
    number(damage) && dr_valid_critical(crit, hits) && dr_valid_stats(values, crit, hits, damage)
}
fn section(first: u32, count: u32, cursor: &mut usize, len: usize) -> bool {
    let start = first as usize;
    let count = count as usize;
    if start > len || count > len - start || (count != 0 && start != *cursor) {
        return false;
    }
    *cursor += count;
    true
}
unsafe fn rows<'a, T>(ptr: *const T, len: usize) -> &'a [T] {
    if len == 0 {
        &[]
    } else {
        unsafe { core::slice::from_raw_parts(ptr, len) }
    }
}
#[no_mangle]
pub unsafe extern "C" fn dr_meter_view(
    duration: f64,
    players: *const Player,
    np: usize,
    pets: *const Pet,
    na: usize,
    skills: *const Skill,
    ns: usize,
    targets: *const Target,
    nt: usize,
    details: *const Detail,
    nd: usize,
) -> bool {
    if !(0.0..=1e9).contains(&duration) || np > 5 || na > 64 || ns > 8192 || nt > 8192 || nd > 32768
    {
        return false;
    }
    let (players, pets, skills, targets, details) = unsafe {
        (
            rows(players, np),
            rows(pets, na),
            rows(skills, ns),
            rows(targets, nt),
            rows(details, nd),
        )
    };
    for s in skills {
        if !terminated(&s.name)
            || !terminated(&s.element)
            || !terminated(&s.component)
            || !number(s.dps)
            || !stats(&s.crit, &s.values, s.hits, s.damage)
        {
            return false;
        }
    }
    for (i, p) in players.iter().enumerate() {
        if players.iter().take(i).any(|other| p.id == other.id) {
            return false;
        }
    }
    for (i, pet) in pets.iter().enumerate() {
        if pet.key == 0
            || !players.iter().any(|p| p.id == pet.row.id)
            || pets
                .iter()
                .take(i)
                .any(|other| other.key == pet.key && other.row.id == pet.row.id)
        {
            return false;
        }
    }
    let (mut sc, mut tc, mut dc) = (0, 0, 0);
    for p in players.iter().chain(pets.iter().map(|pet| &pet.row)) {
        if !dr_player(p)
            || !section(p.first_skill, p.skills, &mut sc, ns)
            || !section(p.first_target, p.targets, &mut tc, nt)
        {
            return false;
        }
        for t in targets
            .iter()
            .skip(p.first_target as usize)
            .take(p.targets as usize)
        {
            if !terminated(&t.name)
                || !number(t.damage)
                || !number(t.dps)
                || !number(t.loss)
                || !section(t.first, t.count, &mut dc, nd)
            {
                return false;
            }
            for d in details.iter().skip(t.first as usize).take(t.count as usize) {
                if d.skill < p.first_skill
                    || d.skill - p.first_skill >= p.skills
                    || !stats(&d.crit, &d.values, d.hits, d.damage)
                {
                    return false;
                }
            }
        }
    }
    sc == ns && tc == nt && dc == nd
}
