//! Allocation-free normalization of Dungeon Runner history streams.
//!
//! The input and output are complete history files, including their 16-byte
//! headers.  The output is always a version-5 stream.  All multibyte wire
//! values are little endian and all rows are packed, so this module deliberately
//! uses byte accessors instead of referencing potentially unaligned C structs.

use core::cmp::Ordering;

pub const DR_HISTORY_MAX_BYTES: usize = 128 * 1024 * 1024;
pub const DR_HISTORY_WORKSPACE_SIZE: usize = VIEW_CAPACITY + SCRATCH_SIZE;

pub const DR_HISTORY_OK: i32 = 0;
pub const DR_HISTORY_INVALID_ARGUMENT: i32 = 1;
pub const DR_HISTORY_INVALID_FORMAT: i32 = 2;
pub const DR_HISTORY_INVALID_DATA: i32 = 3;
pub const DR_HISTORY_CHECKSUM: i32 = 4;
pub const DR_HISTORY_OUTPUT_TOO_SMALL: i32 = 5;
pub const DR_HISTORY_WORKSPACE_TOO_SMALL: i32 = 6;
pub const DR_HISTORY_TOO_LARGE: i32 = 7;
pub const DR_HISTORY_DUPLICATE: i32 = 8;

const CURRENT_MAGIC: u32 = 0x3448_5244;
const OLD_MAGIC: u32 = 0x3348_5244;
const PREVIOUS_MAGIC: u32 = 0x3248_5244;
const LEGACY_MAGIC: u32 = 0x3148_5244;
const CURRENT_VERSION: u32 = 5;

const FNV_OFFSET: u32 = 2_166_136_261;

const MAX_PLAYERS: u32 = 5;
const MAX_PETS: u32 = 64;
const MAX_SKILLS: u32 = 8192;
const MAX_TARGETS: u32 = 8192;
const MAX_DETAILS: u32 = 32768;
const MAX_RECORDS: usize = 20;

const RECORD_HEADER_SIZE: usize = 204;
const VIEW_HEADER_SIZE: usize = 28;
const PLAYER_SIZE: usize = 160;
const PET_SIZE: usize = 168;
const SKILL_SIZE: usize = 220;
const TARGET_SIZE: usize = 112;
const DETAIL_SIZE: usize = 88;

const OLD_SKILL_SIZE: usize = 212;
const OLD_PLAYER_SIZE: usize = 13_660;
const OLD_PET_SIZE: usize = 13_668;
const OLD_VIEW_SIZE: usize = 943_068;
const PREVIOUS_VIEW_SIZE: usize = 68_312;
const LEGACY_SKILL_SIZE: usize = 140;
const LEGACY_PLAYER_SIZE: usize = 9_052;
const LEGACY_VIEW_SIZE: usize = 45_272;
const OLD_RECORD_SIZE: usize = 1_886_344;
const PREVIOUS_RECORD_SIZE: usize = 136_832;
const LEGACY_RECORD_SIZE: usize = 45_480;

const OLD_VIEW_PLAYERS: usize = 12;
const OLD_VIEW_PET_COUNT: usize = 68_312;
const OLD_VIEW_PETS: usize = 68_316;
const LEGACY_VIEW_PLAYERS: usize = 12;

// The workspace uses separate maximum-sized regions.  This lets conversion
// append rows without knowing the final counts in advance.  write_view compacts
// the regions into the actual packed v5 wire representation.
const PLAYERS_REGION: usize = VIEW_HEADER_SIZE;
const PETS_REGION: usize = PLAYERS_REGION + MAX_PLAYERS as usize * PLAYER_SIZE;
const SKILLS_REGION: usize = PETS_REGION + MAX_PETS as usize * PET_SIZE;
const TARGETS_REGION: usize = SKILLS_REGION + MAX_SKILLS as usize * SKILL_SIZE;
const DETAILS_REGION: usize = TARGETS_REGION + MAX_TARGETS as usize * TARGET_SIZE;
const VIEW_CAPACITY: usize = DETAILS_REGION + MAX_DETAILS as usize * DETAIL_SIZE;

const _: () = {
    assert!(DR_HISTORY_WORKSPACE_SIZE == VIEW_CAPACITY + SCRATCH_SIZE);
    assert!(PLAYERS_REGION == 28);
    assert!(PETS_REGION == 828);
    assert!(SKILLS_REGION == 11_580);
    assert!(TARGETS_REGION == 1_813_820);
    assert!(DETAILS_REGION == 2_731_324);
    assert!(VIEW_CAPACITY == 5_614_908);
    assert!(OLD_PLAYER_SIZE == 92 + 64 * OLD_SKILL_SIZE);
    assert!(OLD_PET_SIZE == 8 + OLD_PLAYER_SIZE);
    assert!(OLD_VIEW_SIZE == OLD_VIEW_PETS + MAX_PETS as usize * OLD_PET_SIZE);
    assert!(PREVIOUS_VIEW_SIZE == OLD_VIEW_PLAYERS + MAX_PLAYERS as usize * OLD_PLAYER_SIZE);
    assert!(LEGACY_PLAYER_SIZE == 92 + 64 * LEGACY_SKILL_SIZE);
    assert!(LEGACY_VIEW_SIZE == LEGACY_VIEW_PLAYERS + MAX_PLAYERS as usize * LEGACY_PLAYER_SIZE);
    assert!(OLD_RECORD_SIZE == 204 + 2 * OLD_VIEW_SIZE + 4);
    assert!(PREVIOUS_RECORD_SIZE == 204 + 2 * PREVIOUS_VIEW_SIZE + 4);
    assert!(LEGACY_RECORD_SIZE == 204 + LEGACY_VIEW_SIZE + 4);
};

// All wire accessors are total.  Invalid internal ranges produce zero/no-op
// rather than reaching a bounds-checked slice operation; callers validate the
// external sizes and counts before relying on those accessors.
fn subslice(bytes: &[u8], start: usize, length: usize) -> Option<&[u8]> {
    let end = start.checked_add(length)?;
    bytes.get(start..end)
}

#[inline]
fn subslice_mut(bytes: &mut [u8], start: usize, length: usize) -> Option<&mut [u8]> {
    let end = start.checked_add(length)?;
    bytes.get_mut(start..end)
}

#[inline]
fn row_at(bytes: &[u8], base: usize, index: usize, size: usize) -> Option<&[u8]> {
    let offset = index.checked_mul(size)?.checked_add(base)?;
    subslice(bytes, offset, size)
}

#[inline]
fn row_at_mut(bytes: &mut [u8], base: usize, index: usize, size: usize) -> Option<&mut [u8]> {
    let offset = index.checked_mul(size)?.checked_add(base)?;
    subslice_mut(bytes, offset, size)
}

#[inline]
fn copy_exact(destination: &mut [u8], source: &[u8]) -> bool {
    if destination.len() != source.len() {
        return false;
    }
    let mut index = 0usize;
    while index < destination.len() {
        let (Some(destination), Some(source)) = (destination.get_mut(index), source.get(index))
        else {
            return false;
        };
        *destination = *source;
        index = index.wrapping_add(1);
    }
    true
}

#[inline]
fn copy_prefix(destination: &mut [u8], source: &[u8], length: usize) -> bool {
    if length > destination.len() || length > source.len() {
        return false;
    }
    let mut index = 0usize;
    while index < length {
        let (Some(destination), Some(source)) = (destination.get_mut(index), source.get(index))
        else {
            return false;
        };
        *destination = *source;
        index = index.wrapping_add(1);
    }
    true
}

#[inline]
fn copy_field(destination: &mut [u8], offset: usize, source: &[u8]) -> bool {
    let Some(field) = subslice_mut(destination, offset, source.len()) else {
        return false;
    };
    copy_exact(field, source)
}

#[inline]
fn copy_between(
    destination: &mut [u8],
    destination_offset: usize,
    source: &[u8],
    source_offset: usize,
    length: usize,
) -> bool {
    let Some(source) = subslice(source, source_offset, length) else {
        return false;
    };
    let Some(destination) = subslice_mut(destination, destination_offset, length) else {
        return false;
    };
    copy_exact(destination, source)
}

#[inline]
fn read_u32(bytes: &[u8], offset: usize) -> u32 {
    let Some(source) = subslice(bytes, offset, 4) else {
        return 0;
    };
    let mut value = [0u8; 4];
    for index in 0..4 {
        let (Some(destination), Some(source)) = (value.get_mut(index), source.get(index)) else {
            return 0;
        };
        *destination = *source;
    }
    u32::from_le_bytes(value)
}

#[inline]
fn read_u64(bytes: &[u8], offset: usize) -> u64 {
    let Some(source) = subslice(bytes, offset, 8) else {
        return 0;
    };
    let mut value = [0u8; 8];
    for index in 0..8 {
        let (Some(destination), Some(source)) = (value.get_mut(index), source.get(index)) else {
            return 0;
        };
        *destination = *source;
    }
    u64::from_le_bytes(value)
}

#[inline]
fn read_i64(bytes: &[u8], offset: usize) -> i64 {
    read_u64(bytes, offset) as i64
}

#[inline]
fn read_f64(bytes: &[u8], offset: usize) -> f64 {
    f64::from_bits(read_u64(bytes, offset))
}

#[inline]
fn write_u32(bytes: &mut [u8], offset: usize, value: u32) {
    let Some(destination) = subslice_mut(bytes, offset, 4) else {
        return;
    };
    let encoded = value.to_le_bytes();
    for index in 0..4 {
        let (Some(destination), Some(source)) = (destination.get_mut(index), encoded.get(index))
        else {
            return;
        };
        *destination = *source;
    }
}

#[inline]
fn write_u64(bytes: &mut [u8], offset: usize, value: u64) {
    let Some(destination) = subslice_mut(bytes, offset, 8) else {
        return;
    };
    let encoded = value.to_le_bytes();
    for index in 0..8 {
        let (Some(destination), Some(source)) = (destination.get_mut(index), encoded.get(index))
        else {
            return;
        };
        *destination = *source;
    }
}

#[inline]
fn write_f64(bytes: &mut [u8], offset: usize, value: f64) {
    write_u64(bytes, offset, value.to_bits());
}

#[inline]
fn zero(bytes: &mut [u8]) {
    for index in 0..bytes.len() {
        let Some(byte) = bytes.get_mut(index) else {
            return;
        };
        *byte = 0;
    }
}

#[inline]
fn hash_into(sum: u32, bytes: &[u8]) -> u32 {
    unsafe { super::history::dr_history_hash(sum, bytes.as_ptr(), bytes.len()) }
}

#[inline]
fn fnv1a(bytes: &[u8]) -> u32 {
    hash_into(FNV_OFFSET, bytes)
}

#[inline]
fn terminated(bytes: &[u8]) -> bool {
    for index in 0..bytes.len() {
        let Some(&byte) = bytes.get(index) else {
            return false;
        };
        if byte == 0 {
            return true;
        }
    }
    false
}

#[inline]
fn text(bytes: &[u8]) -> &[u8] {
    let mut length = 0usize;
    while length < bytes.len() {
        let Some(&byte) = bytes.get(length) else {
            break;
        };
        if byte == 0 {
            break;
        }
        length = length.wrapping_add(1);
    }
    bytes.get(..length).unwrap_or(&[])
}

fn text_cmp(a: &[u8], b: &[u8]) -> Ordering {
    let a = text(a);
    let b = text(b);
    let common = if a.len() < b.len() { a.len() } else { b.len() };
    for index in 0..common {
        let (Some(&left), Some(&right)) = (a.get(index), b.get(index)) else {
            return a.len().cmp(&b.len());
        };
        if left < right {
            return Ordering::Less;
        }
        if left > right {
            return Ordering::Greater;
        }
    }
    a.len().cmp(&b.len())
}

#[inline]
fn text_eq(a: &[u8], b: &[u8]) -> bool {
    text_cmp(a, b) == Ordering::Equal
}

#[inline]
fn number(value: f64) -> bool {
    (0.0..=1e15).contains(&value)
}

// ---------------------------------------------------------------------------
// All views use the same validation as the live damage meter. Each packed
// region is bounded by the layout assertions above and contains only integer,
// float and byte fields, so no additional alignment or bit constraints apply.
fn valid_view(view: &View) -> bool {
    if view.bytes.len() < VIEW_CAPACITY
        || view.players > MAX_PLAYERS
        || view.pets > MAX_PETS
        || view.skills > MAX_SKILLS
        || view.targets > MAX_TARGETS
        || view.details > MAX_DETAILS
    {
        return false;
    }
    let base = view.bytes.as_ptr();
    unsafe {
        super::meter::dr_meter_view(
            view.duration,
            base.add(PLAYERS_REGION).cast(),
            view.players as usize,
            base.add(PETS_REGION).cast(),
            view.pets as usize,
            base.add(SKILLS_REGION).cast(),
            view.skills as usize,
            base.add(TARGETS_REGION).cast(),
            view.targets as usize,
            base.add(DETAILS_REGION).cast(),
            view.details as usize,
        )
    }
}

fn valid_record_metadata(metadata: &[u8], first_players: u32, first_pets: u32) -> bool {
    if metadata.len() != RECORD_HEADER_SIZE {
        return false;
    }
    let id = read_u64(metadata, 0);
    let started = read_i64(metadata, 8);
    let ended = read_i64(metadata, 16);
    let flags = read_u32(metadata, 24);
    id != 0
        && id != u64::MAX
        && started > 0
        && ended >= started
        && ended <= 32_503_680_000
        && flags <= 7
        && terminated(subslice(metadata, 28, 128).unwrap_or(&[]))
        && terminated(subslice(metadata, 156, 48).unwrap_or(&[]))
        && first_players != 0
        && first_pets == 0
}

// ---------------------------------------------------------------------------
// The normalized view is held in three maximum-sized dynamic regions plus the
// fixed player/pet regions.  Counts, rather than pointers, describe its rows.

struct View<'a> {
    bytes: &'a mut [u8],
    players: u32,
    duration: f64,
    pets: u32,
    skills: u32,
    targets: u32,
    details: u32,
}

impl<'a> View<'a> {
    fn new(bytes: &'a mut [u8]) -> Self {
        Self {
            bytes,
            players: 0,
            duration: 0.0,
            pets: 0,
            skills: 0,
            targets: 0,
            details: 0,
        }
    }

    fn set(
        &mut self,
        players: u32,
        duration: f64,
        pets: u32,
        skills: u32,
        targets: u32,
        details: u32,
    ) {
        self.players = players;
        self.duration = duration;
        self.pets = pets;
        self.skills = skills;
        self.targets = targets;
        self.details = details;
    }

    fn clear_for_old(&mut self, players: u32, duration: f64) {
        self.set(players, duration, 0, 0, 0, 0);
    }

    fn player_mut(&mut self, index: usize) -> Option<&mut [u8]> {
        row_at_mut(self.bytes, PLAYERS_REGION, index, PLAYER_SIZE)
    }

    fn pet_mut(&mut self, index: usize) -> Option<&mut [u8]> {
        row_at_mut(self.bytes, PETS_REGION, index, PET_SIZE)
    }

    fn skill_mut(&mut self, index: usize) -> Option<&mut [u8]> {
        row_at_mut(self.bytes, SKILLS_REGION, index, SKILL_SIZE)
    }

    fn target_mut(&mut self, index: usize) -> Option<&mut [u8]> {
        row_at_mut(self.bytes, TARGETS_REGION, index, TARGET_SIZE)
    }

    fn detail_mut(&mut self, index: usize) -> Option<&mut [u8]> {
        row_at_mut(self.bytes, DETAILS_REGION, index, DETAIL_SIZE)
    }

    fn write_player(&mut self, index: usize, row: &[u8]) -> bool {
        let Some(output) = self.player_mut(index) else {
            return false;
        };
        zero(output);
        copy_exact(output, row)
    }

    fn write_player_prefix(&mut self, index: usize, row: &[u8]) -> bool {
        let Some(output) = self.player_mut(index) else {
            return false;
        };
        zero(output);
        copy_prefix(output, row, row.len())
    }

    fn write_pet(&mut self, index: usize, key: u64, row: &[u8]) -> bool {
        let Some(output) = self.pet_mut(index) else {
            return false;
        };
        zero(output);
        write_u64(output, 0, key);
        copy_field(output, 8, row)
    }

    fn write_pet_prefix(&mut self, index: usize, key: &[u8], row: &[u8]) -> bool {
        let Some(output) = self.pet_mut(index) else {
            return false;
        };
        zero(output);
        if !copy_field(output, 0, key) {
            return false;
        }
        copy_field(output, 8, row)
    }

    fn write_skill_prefix(&mut self, index: usize, row: &[u8]) -> bool {
        let Some(output) = self.skill_mut(index) else {
            return false;
        };
        zero(output);
        if !copy_prefix(output, row, row.len()) {
            return false;
        }
        if read_u64(output, 172) == 0 {
            write_u64(output, 172, (index as u64).wrapping_add(1));
        }
        true
    }

    fn write_target(&mut self, index: usize, row: &[u8]) -> bool {
        let Some(output) = self.target_mut(index) else {
            return false;
        };
        zero(output);
        copy_exact(output, row)
    }

    fn write_detail_prefix(&mut self, index: usize, row: &[u8]) -> bool {
        let Some(output) = self.detail_mut(index) else {
            return false;
        };
        zero(output);
        copy_prefix(output, row, row.len())
    }

    fn append_skill(&mut self, skill: &SkillAccum, key: u64) -> bool {
        let index = self.skills as usize;
        if index >= MAX_SKILLS as usize {
            return false;
        }
        let Some(output) = self.skill_mut(index) else {
            return false;
        };
        zero(output);
        if !copy_field(output, 0, &skill.name)
            || !copy_field(output, 80, &skill.element)
            || !copy_field(output, 96, &skill.component)
        {
            return false;
        }
        write_f64(output, 120, skill.damage);
        write_f64(output, 128, skill.dps);
        write_u32(output, 136, skill.hits);
        write_u64(output, 172, key);
        self.skills = self.skills.wrapping_add(1);
        true
    }

    fn append_target(&mut self, target: &TargetAccum) -> bool {
        let index = self.targets as usize;
        if index >= MAX_TARGETS as usize {
            return false;
        }
        let Some(output) = self.target_mut(index) else {
            return false;
        };
        zero(output);
        write_u64(output, 0, target.id);
        if !copy_field(output, 8, &target.name) {
            return false;
        }
        write_f64(output, 72, target.damage);
        write_f64(output, 80, target.dps);
        write_u32(output, 88, target.hits);
        write_u32(output, 92, target.first_detail);
        write_u32(output, 96, target.detail_count);
        self.targets = self.targets.wrapping_add(1);
        true
    }

    fn append_detail(&mut self, detail: &DetailAccum) -> bool {
        let index = self.details as usize;
        if index >= MAX_DETAILS as usize {
            return false;
        }
        let Some(output) = self.detail_mut(index) else {
            return false;
        };
        zero(output);
        write_u32(output, 0, detail.skill);
        write_f64(output, 4, detail.damage);
        write_u32(output, 12, detail.hits);
        self.details = self.details.wrapping_add(1);
        true
    }
}

// ---------------------------------------------------------------------------
// Fixed old-row aggregation.  Each old player has at most 64 source skills,
// hence at most 64 unique skills, targets, and (target, skill) details.

#[repr(C, packed)]
#[derive(Copy, Clone)]
struct SkillAccum {
    name: [u8; 80],
    element: [u8; 16],
    component: [u8; 24],
    damage: f64,
    dps: f64,
    hits: u32,
    index: u32,
}

impl SkillAccum {
    fn new() -> Self {
        Self {
            name: [0; 80],
            element: [0; 16],
            component: [0; 24],
            damage: 0.0,
            dps: 0.0,
            hits: 0,
            index: 0,
        }
    }
}

#[repr(C, packed)]
#[derive(Copy, Clone)]
struct TargetAccum {
    id: u64,
    name: [u8; 64],
    damage: f64,
    dps: f64,
    hits: u32,
    first_detail: u32,
    detail_count: u32,
}

impl TargetAccum {
    fn new() -> Self {
        Self {
            id: 0,
            name: [0; 64],
            damage: 0.0,
            dps: 0.0,
            hits: 0,
            first_detail: 0,
            detail_count: 0,
        }
    }
}

#[repr(C, packed)]
#[derive(Copy, Clone)]
struct DetailAccum {
    skill: u32,
    damage: f64,
    hits: u32,
}

impl DetailAccum {
    fn new() -> Self {
        Self {
            skill: 0,
            damage: 0.0,
            hits: 0,
        }
    }
}

const SKILLS_SCRATCH_SIZE: usize = 64 * core::mem::size_of::<SkillAccum>();
const TARGETS_SCRATCH_SIZE: usize = 64 * core::mem::size_of::<TargetAccum>();
const DETAILS_SCRATCH_SIZE: usize = 64 * core::mem::size_of::<DetailAccum>();
const TARGETS_SCRATCH_OFFSET: usize = SKILLS_SCRATCH_SIZE;
const DETAILS_SCRATCH_OFFSET: usize = TARGETS_SCRATCH_OFFSET + TARGETS_SCRATCH_SIZE;
const LEGACY_SCRATCH_OFFSET: usize = DETAILS_SCRATCH_OFFSET + DETAILS_SCRATCH_SIZE;
const SCRATCH_SIZE: usize = LEGACY_SCRATCH_OFFSET + OLD_PLAYER_SIZE;

const _: () = {
    assert!(core::mem::size_of::<SkillAccum>() == 144);
    assert!(core::mem::size_of::<TargetAccum>() == 100);
    assert!(core::mem::size_of::<DetailAccum>() == 16);
    assert!(SCRATCH_SIZE == 30_300);
};

struct Scratch<'a> {
    skills: &'a mut [SkillAccum],
    targets: &'a mut [TargetAccum],
    details: &'a mut [DetailAccum],
    legacy: &'a mut [u8],
}

// The caller supplies byte storage, not a typed/aligned Rust allocation.  The
// accumulator types are packed (alignment 1), and Scratch::new zeroes the bytes
// before any typed reference is formed.  Each region is disjoint and checked
// against the scratch length before the raw slice pointer is formed.
unsafe fn scratch_slice_mut<'a, T>(
    pointer: *mut u8,
    offset: usize,
    count: usize,
    total: usize,
) -> Option<&'a mut [T]> {
    if core::mem::align_of::<T>() != 1 {
        return None;
    }
    let length = count.checked_mul(core::mem::size_of::<T>())?;
    let end = offset.checked_add(length)?;
    if end > total {
        return None;
    }
    let pointer = pointer.wrapping_add(offset) as *mut T;
    Some(unsafe { &mut *core::ptr::slice_from_raw_parts_mut(pointer, count) })
}

impl<'a> Scratch<'a> {
    fn new(bytes: &'a mut [u8]) -> Option<Self> {
        if bytes.len() < SCRATCH_SIZE {
            return None;
        }
        zero(bytes);
        let pointer = bytes.as_mut_ptr();
        let skills = unsafe { scratch_slice_mut(pointer, 0, 64, SCRATCH_SIZE) }?;
        let targets =
            unsafe { scratch_slice_mut(pointer, TARGETS_SCRATCH_OFFSET, 64, SCRATCH_SIZE) }?;
        let details =
            unsafe { scratch_slice_mut(pointer, DETAILS_SCRATCH_OFFSET, 64, SCRATCH_SIZE) }?;
        let legacy = unsafe {
            scratch_slice_mut::<u8>(
                pointer,
                LEGACY_SCRATCH_OFFSET,
                OLD_PLAYER_SIZE,
                SCRATCH_SIZE,
            )
        }?;
        Some(Self {
            skills,
            targets,
            details,
            legacy,
        })
    }
}

fn workspace_parts<'a>(workspace: &'a mut [u8]) -> Result<(View<'a>, Scratch<'a>), i32> {
    if workspace.len() < DR_HISTORY_WORKSPACE_SIZE {
        return Err(DR_HISTORY_WORKSPACE_TOO_SMALL);
    }
    let (view_bytes, scratch_bytes) = workspace
        .split_at_mut_checked(VIEW_CAPACITY)
        .ok_or(DR_HISTORY_WORKSPACE_TOO_SMALL)?;
    let view = View::new(view_bytes);
    let scratch = Scratch::new(scratch_bytes).ok_or(DR_HISTORY_WORKSPACE_TOO_SMALL)?;
    Ok((view, scratch))
}

fn skill_key_cmp(a: &SkillAccum, b: &SkillAccum) -> Ordering {
    let ordering = text_cmp(&a.name, &b.name);
    if ordering != Ordering::Equal {
        return ordering;
    }
    let ordering = text_cmp(&a.component, &b.component);
    if ordering != Ordering::Equal {
        return ordering;
    }
    text_cmp(&a.element, &b.element)
}

fn skill_value_cmp(a: &SkillAccum, b: &SkillAccum) -> Ordering {
    if a.damage != b.damage {
        if a.damage > b.damage {
            Ordering::Less
        } else {
            Ordering::Greater
        }
    } else {
        skill_key_cmp(a, b)
    }
}

fn target_key_cmp(a: &TargetAccum, b: &TargetAccum) -> Ordering {
    let a_id = a.id;
    let b_id = b.id;
    let ordering = a_id.cmp(&b_id);
    if ordering != Ordering::Equal {
        return ordering;
    }
    text_cmp(&a.name, &b.name)
}

fn target_value_cmp(a: &TargetAccum, b: &TargetAccum) -> Ordering {
    if a.damage != b.damage {
        if a.damage > b.damage {
            Ordering::Less
        } else {
            Ordering::Greater
        }
    } else {
        // This is the C++ comparator.  The preceding key sort makes equal
        // comparisons deterministic without adding a new ordering rule.
        text_cmp(&a.name, &b.name)
    }
}

fn detail_value_cmp(a: &DetailAccum, b: &DetailAccum) -> Ordering {
    if a.damage != b.damage {
        if a.damage > b.damage {
            Ordering::Less
        } else {
            Ordering::Greater
        }
    } else {
        let a_skill = a.skill;
        let b_skill = b.skill;
        a_skill.cmp(&b_skill)
    }
}

// Small insertion sorts need no allocator.  They are stable for equal target
// comparators, retaining the map-key order established immediately before.
// swap_copy uses checked accesses for both reads and writes.
fn swap_copy<T: Copy>(items: &mut [T], left: usize, right: usize) -> bool {
    let Some(&left_value) = items.get(left) else {
        return false;
    };
    let Some(&right_value) = items.get(right) else {
        return false;
    };
    let Some(slot) = items.get_mut(left) else {
        return false;
    };
    *slot = right_value;
    let Some(slot) = items.get_mut(right) else {
        return false;
    };
    *slot = left_value;
    true
}

fn sort_skills(items: &mut [SkillAccum]) {
    for index in 1..items.len() {
        let mut cursor = index;
        while cursor > 0 {
            let previous = cursor.wrapping_sub(1);
            let ordering = match (items.get(cursor), items.get(previous)) {
                (Some(current), Some(previous)) => skill_value_cmp(current, previous),
                _ => return,
            };
            if ordering != Ordering::Less {
                break;
            }
            if !swap_copy(items, cursor, previous) {
                return;
            }
            cursor = previous;
        }
    }
}

fn sort_targets(items: &mut [TargetAccum]) {
    for index in 1..items.len() {
        let mut cursor = index;
        while cursor > 0 {
            let previous = cursor.wrapping_sub(1);
            let ordering = match (items.get(cursor), items.get(previous)) {
                (Some(current), Some(previous)) => target_key_cmp(current, previous),
                _ => return,
            };
            if ordering != Ordering::Less {
                break;
            }
            if !swap_copy(items, cursor, previous) {
                return;
            }
            cursor = previous;
        }
    }
    for index in 1..items.len() {
        let mut cursor = index;
        while cursor > 0 {
            let previous = cursor.wrapping_sub(1);
            let ordering = match (items.get(cursor), items.get(previous)) {
                (Some(current), Some(previous)) => target_value_cmp(current, previous),
                _ => return,
            };
            if ordering != Ordering::Less {
                break;
            }
            if !swap_copy(items, cursor, previous) {
                return;
            }
            cursor = previous;
        }
    }
}

fn sort_details(items: &mut [DetailAccum]) {
    for index in 1..items.len() {
        let mut cursor = index;
        while cursor > 0 {
            let previous = cursor.wrapping_sub(1);
            let ordering = match (items.get(cursor), items.get(previous)) {
                (Some(current), Some(previous)) => detail_value_cmp(current, previous),
                _ => return,
            };
            if ordering != Ordering::Less {
                break;
            }
            if !swap_copy(items, cursor, previous) {
                return;
            }
            cursor = previous;
        }
    }
}

fn skill_matches(skill: &SkillAccum, source: &[u8]) -> bool {
    text_eq(&skill.name, subslice(source, 0, 80).unwrap_or(&[]))
        && text_eq(&skill.component, subslice(source, 96, 24).unwrap_or(&[]))
        && text_eq(&skill.element, subslice(source, 80, 16).unwrap_or(&[]))
}

fn find_skill(skills: &[SkillAccum], length: usize, source: &[u8]) -> Option<usize> {
    for index in 0..length {
        let skill = skills.get(index)?;
        if skill_matches(skill, source) {
            return Some(index);
        }
    }
    None
}

fn find_target(targets: &[TargetAccum], length: usize, id: u64, name: &[u8]) -> Option<usize> {
    for index in 0..length {
        let target = targets.get(index)?;
        if target.id == id && text_eq(&target.name, name) {
            return Some(index);
        }
    }
    None
}

fn find_detail(details: &[DetailAccum], length: usize, skill: u32) -> Option<usize> {
    for index in 0..length {
        let detail = details.get(index)?;
        if detail.skill == skill {
            return Some(index);
        }
    }
    None
}

fn convert_row(
    view: &mut View,
    old: &[u8],
    skills: &mut [SkillAccum],
    target_rows: &mut [TargetAccum],
    details: &mut [DetailAccum],
) -> Option<[u8; PLAYER_SIZE]> {
    if old.len() != OLD_PLAYER_SIZE || !terminated(subslice(old, 4, 64).unwrap_or(&[])) {
        return None;
    }
    let old_skill_count = read_u32(old, 88);
    if old_skill_count > 64 {
        return None;
    }
    for index in 0..64 {
        *skills.get_mut(index)? = SkillAccum::new();
        *target_rows.get_mut(index)? = TargetAccum::new();
    }
    let mut skill_length = 0usize;
    let mut target_length = 0usize;

    for source_index in 0..old_skill_count as usize {
        let source = row_at(old, 92, source_index, OLD_SKILL_SIZE)?;
        if !terminated(subslice(source, 0, 80).unwrap_or(&[]))
            || !terminated(subslice(source, 96, 24).unwrap_or(&[]))
            || !terminated(subslice(source, 80, 16).unwrap_or(&[]))
            || !terminated(subslice(source, 140, 64).unwrap_or(&[]))
            || !number(read_f64(source, 120))
            || !number(read_f64(source, 128))
        {
            return None;
        }
        let damage = read_f64(source, 120);
        let dps = read_f64(source, 128);
        let hits = read_u32(source, 136);
        let skill_index = match find_skill(skills, skill_length, source) {
            Some(index) => index,
            None => {
                if skill_length == 64 {
                    return None;
                }
                let index = skill_length;
                *skills.get_mut(index)? = SkillAccum::new();
                skill_length = skill_length.wrapping_add(1);
                index
            }
        };
        {
            let skill = skills.get_mut(skill_index)?;
            if !copy_between(&mut skill.name, 0, source, 0, 80)
                || !copy_between(&mut skill.element, 0, source, 80, 16)
                || !copy_between(&mut skill.component, 0, source, 96, 24)
            {
                return None;
            }
            skill.damage += damage;
            skill.dps += dps;
            skill.hits = skill.hits.saturating_add(hits);
        }

        let target_id = read_u64(source, 204);
        let target_name = subslice(source, 140, 64).unwrap_or(&[]);
        let target_index = match find_target(target_rows, target_length, target_id, target_name) {
            Some(index) => index,
            None => {
                if target_length == 64 {
                    return None;
                }
                let index = target_length;
                *target_rows.get_mut(index)? = TargetAccum::new();
                target_length = target_length.wrapping_add(1);
                index
            }
        };
        {
            let target = target_rows.get_mut(target_index)?;
            target.id = target_id;
            if !copy_between(&mut target.name, 0, source, 140, 64) {
                return None;
            }
            target.damage += damage;
            target.dps += dps;
            target.hits = target.hits.saturating_add(hits);
        }
    }

    let total_skills = (view.skills as usize).checked_add(skill_length)?;
    let total_targets = (view.targets as usize).checked_add(target_length)?;
    let total_details = (view.details as usize).checked_add(old_skill_count as usize)?;
    if total_skills > MAX_SKILLS as usize
        || total_targets > MAX_TARGETS as usize
        || total_details > MAX_DETAILS as usize
    {
        return None;
    }

    let mut row = [0u8; PLAYER_SIZE];
    if !copy_between(&mut row, 0, old, 0, 92) {
        return None;
    }
    write_u32(&mut row, 88, skill_length as u32);
    write_u32(&mut row, 92, view.skills);
    write_u32(&mut row, 96, target_length as u32);
    write_u32(&mut row, 100, view.targets);

    sort_skills(skills.get_mut(..skill_length)?);
    for index in 0..skill_length {
        let global = view.skills;
        let skill = skills.get_mut(index)?;
        skill.index = global;
        if !view.append_skill(skill, (global as u64).wrapping_add(1)) {
            return None;
        }
    }

    sort_targets(target_rows.get_mut(..target_length)?);
    for target_index in 0..target_length {
        let target_snapshot = *target_rows.get(target_index)?;
        for index in 0..64 {
            *details.get_mut(index)? = DetailAccum::new();
        }
        let mut detail_length = 0usize;
        for source_index in 0..old_skill_count as usize {
            let source = row_at(old, 92, source_index, OLD_SKILL_SIZE)?;
            if read_u64(source, 204) != target_snapshot.id
                || !text_eq(
                    subslice(source, 140, 64).unwrap_or(&[]),
                    &target_snapshot.name,
                )
            {
                continue;
            }
            let skill_index = find_skill(skills, skill_length, source)?;
            let global_skill = skills.get(skill_index)?.index;
            let detail_index = match find_detail(details, detail_length, global_skill) {
                Some(index) => index,
                None => {
                    if detail_length == 64 {
                        return None;
                    }
                    let index = detail_length;
                    let detail = details.get_mut(index)?;
                    *detail = DetailAccum::new();
                    detail.skill = global_skill;
                    detail_length = detail_length.wrapping_add(1);
                    index
                }
            };
            let detail = details.get_mut(detail_index)?;
            detail.damage += read_f64(source, 120);
            detail.hits = detail.hits.saturating_add(read_u32(source, 136));
        }
        sort_details(details.get_mut(..detail_length)?);
        let first_detail = view.details;
        for detail_index in 0..detail_length {
            let detail = details.get(detail_index)?;
            if !view.append_detail(detail) {
                return None;
            }
        }
        {
            let target = target_rows.get_mut(target_index)?;
            target.first_detail = first_detail;
            target.detail_count = detail_length as u32;
        }
        if !view.append_target(target_rows.get(target_index)?) {
            return None;
        }
    }

    Some(row)
}

fn convert_fixed_view(
    view: &mut View,
    source: &[u8],
    with_pets: bool,
    scratch: &mut Scratch,
) -> bool {
    let expected = if with_pets {
        OLD_VIEW_SIZE
    } else {
        PREVIOUS_VIEW_SIZE
    };
    if source.len() != expected {
        return false;
    }
    let players = read_u32(source, 0);
    if players > MAX_PLAYERS {
        return false;
    }
    view.clear_for_old(players, read_f64(source, 4));
    for index in 0..players as usize {
        let Some(source_row) = row_at(source, OLD_VIEW_PLAYERS, index, OLD_PLAYER_SIZE) else {
            return false;
        };
        let Some(row) = convert_row(
            view,
            source_row,
            &mut *scratch.skills,
            &mut *scratch.targets,
            &mut *scratch.details,
        ) else {
            return false;
        };
        if !view.write_player(index, &row) {
            return false;
        }
    }
    if with_pets {
        let pets = read_u32(source, OLD_VIEW_PET_COUNT);
        if pets > MAX_PETS {
            return false;
        }
        view.pets = pets;
        for index in 0..pets as usize {
            let Some(pet) = row_at(source, OLD_VIEW_PETS, index, OLD_PET_SIZE) else {
                return false;
            };
            let key = read_u64(pet, 0);
            let Some(source_row) = subslice(pet, 8, OLD_PLAYER_SIZE) else {
                return false;
            };
            let Some(row) = convert_row(
                view,
                source_row,
                &mut *scratch.skills,
                &mut *scratch.targets,
                &mut *scratch.details,
            ) else {
                return false;
            };
            if !view.write_pet(index, key, &row) {
                return false;
            }
        }
    }
    valid_view(view)
}

fn convert_legacy_view(view: &mut View, source: &[u8], scratch: &mut Scratch) -> bool {
    if source.len() != LEGACY_VIEW_SIZE {
        return false;
    }
    let players = read_u32(source, 0);
    if players > MAX_PLAYERS {
        return false;
    }
    view.clear_for_old(players, read_f64(source, 4));
    for index in 0..players as usize {
        let Some(legacy) = row_at(source, LEGACY_VIEW_PLAYERS, index, LEGACY_PLAYER_SIZE) else {
            return false;
        };
        let skill_count = read_u32(legacy, 88);
        if skill_count > 64 {
            return false;
        }
        // Convert through the same OldPlayerRow path as the C++ adapter.  The
        // synthetic counterpart is exactly the 13-byte literal copied there.
        let old = {
            let legacy_output = &mut scratch.legacy;
            let Some(old) = subslice_mut(legacy_output, 0, OLD_PLAYER_SIZE) else {
                return false;
            };
            zero(old);
            if !copy_between(old, 0, legacy, 0, 92) {
                return false;
            }
            for skill_index in 0..skill_count as usize {
                let Some(legacy_skill) = row_at(legacy, 92, skill_index, LEGACY_SKILL_SIZE) else {
                    return false;
                };
                let Some(old_skill) = row_at_mut(old, 92, skill_index, OLD_SKILL_SIZE) else {
                    return false;
                };
                if !copy_prefix(old_skill, legacy_skill, LEGACY_SKILL_SIZE)
                    || !copy_between(old_skill, 140, b"Not recorded\0", 0, 13)
                {
                    return false;
                }
            }
            old
        };
        let Some(row) = convert_row(
            view,
            old,
            &mut *scratch.skills,
            &mut *scratch.targets,
            &mut *scratch.details,
        ) else {
            return false;
        };
        if !view.write_player(index, &row) {
            return false;
        }
    }
    valid_view(view)
}

// ---------------------------------------------------------------------------
// Stream cursor and output writer.

struct Cursor<'a> {
    bytes: &'a [u8],
    position: usize,
    checksum: u32,
}

impl<'a> Cursor<'a> {
    fn new(bytes: &'a [u8]) -> Self {
        Self {
            bytes,
            position: 0,
            checksum: FNV_OFFSET,
        }
    }

    fn remaining(&self) -> usize {
        self.bytes.len().wrapping_sub(self.position)
    }

    fn take(&mut self, length: usize) -> Option<&'a [u8]> {
        let start = self.position;
        let end = start.checked_add(length)?;
        if end > self.bytes.len() {
            return None;
        }
        let part = subslice(self.bytes, start, length)?;
        self.checksum = hash_into(self.checksum, part);
        self.position = end;
        Some(part)
    }
}

struct Output<'a> {
    bytes: &'a mut [u8],
    length: usize,
    counting: bool,
}

impl<'a> Output<'a> {
    fn new(bytes: &'a mut [u8]) -> Self {
        Self {
            bytes,
            length: 0,
            counting: false,
        }
    }

    fn counting(bytes: &'a mut [u8]) -> Self {
        Self {
            bytes,
            length: 0,
            counting: true,
        }
    }

    fn put(&mut self, data: &[u8]) -> Result<(), i32> {
        let new_length = self
            .length
            .checked_add(data.len())
            .ok_or(DR_HISTORY_TOO_LARGE)?;
        if new_length > DR_HISTORY_MAX_BYTES {
            return Err(DR_HISTORY_TOO_LARGE);
        }
        if self.counting {
            self.length = new_length;
            return Ok(());
        }
        if self.length > self.bytes.len() || data.len() > self.bytes.len().wrapping_sub(self.length)
        {
            return Err(DR_HISTORY_OUTPUT_TOO_SMALL);
        }
        let Some(destination) = subslice_mut(self.bytes, self.length, data.len()) else {
            return Err(DR_HISTORY_OUTPUT_TOO_SMALL);
        };
        if !copy_exact(destination, data) {
            return Err(DR_HISTORY_OUTPUT_TOO_SMALL);
        }
        self.length = new_length;
        Ok(())
    }

    fn finish(&mut self) -> Result<usize, i32> {
        if self.counting {
            return Ok(self.length);
        }
        if self.length < 16 {
            return Err(DR_HISTORY_INVALID_DATA);
        }
        let checksum = {
            let Some(payload) = subslice(self.bytes, 16, self.length.wrapping_sub(16)) else {
                return Err(DR_HISTORY_INVALID_DATA);
            };
            fnv1a(payload)
        };
        write_u32(self.bytes, 12, checksum);
        Ok(self.length)
    }
}

fn view_region(bytes: &[u8], region: usize, count: usize, size: usize) -> Result<&[u8], i32> {
    let length = count.checked_mul(size).ok_or(DR_HISTORY_INVALID_DATA)?;
    subslice(bytes, region, length).ok_or(DR_HISTORY_INVALID_DATA)
}

fn write_view(output: &mut Output, view: &View) -> Result<(), i32> {
    let mut header = [0u8; VIEW_HEADER_SIZE];
    write_u32(&mut header, 0, view.players);
    write_f64(&mut header, 4, view.duration);
    write_u32(&mut header, 12, view.pets);
    write_u32(&mut header, 16, view.skills);
    write_u32(&mut header, 20, view.targets);
    write_u32(&mut header, 24, view.details);
    output.put(&header)?;
    output.put(view_region(
        view.bytes,
        PLAYERS_REGION,
        view.players as usize,
        PLAYER_SIZE,
    )?)?;
    output.put(view_region(
        view.bytes,
        PETS_REGION,
        view.pets as usize,
        PET_SIZE,
    )?)?;
    output.put(view_region(
        view.bytes,
        SKILLS_REGION,
        view.skills as usize,
        SKILL_SIZE,
    )?)?;
    output.put(view_region(
        view.bytes,
        TARGETS_REGION,
        view.targets as usize,
        TARGET_SIZE,
    )?)?;
    output.put(view_region(
        view.bytes,
        DETAILS_REGION,
        view.details as usize,
        DETAIL_SIZE,
    )?)?;
    Ok(())
}

fn read_current_view(cursor: &mut Cursor, version: u32, view: &mut View) -> bool {
    let header = match cursor.take(VIEW_HEADER_SIZE) {
        Some(header) => header,
        None => return false,
    };
    let players = read_u32(header, 0);
    let duration = read_f64(header, 4);
    let pets = read_u32(header, 12);
    let skills = read_u32(header, 16);
    let targets = read_u32(header, 20);
    let details = read_u32(header, 24);
    if players > MAX_PLAYERS
        || pets > MAX_PETS
        || skills > MAX_SKILLS
        || targets > MAX_TARGETS
        || details > MAX_DETAILS
        || !(1..=CURRENT_VERSION).contains(&version)
    {
        return false;
    }
    let player_bytes = if version >= 3 {
        PLAYER_SIZE
    } else if version == 2 {
        144
    } else {
        128
    };
    let skill_bytes = if version >= 5 {
        SKILL_SIZE
    } else if version == 4 {
        180
    } else {
        140
    };
    let detail_bytes = if version >= 5 {
        DETAIL_SIZE
    } else if version == 4 {
        48
    } else {
        16
    };
    let size = (players as u64)
        .wrapping_mul(player_bytes as u64)
        .wrapping_add((pets as u64).wrapping_mul((player_bytes as u64).wrapping_add(8)))
        .wrapping_add((skills as u64).wrapping_mul(skill_bytes as u64))
        .wrapping_add((targets as u64).wrapping_mul(TARGET_SIZE as u64))
        .wrapping_add((details as u64).wrapping_mul(detail_bytes as u64));
    if size > cursor.remaining() as u64 {
        return false;
    }
    view.set(players, duration, pets, skills, targets, details);
    for index in 0..players as usize {
        let row = match cursor.take(player_bytes) {
            Some(row) => row,
            None => return false,
        };
        if !view.write_player_prefix(index, row) {
            return false;
        }
    }
    for index in 0..pets as usize {
        let key = match cursor.take(8) {
            Some(key) => key,
            None => return false,
        };
        let row = match cursor.take(player_bytes) {
            Some(row) => row,
            None => return false,
        };
        if !view.write_pet_prefix(index, key, row) {
            return false;
        }
    }
    for index in 0..skills as usize {
        let row = match cursor.take(skill_bytes) {
            Some(row) => row,
            None => return false,
        };
        if !view.write_skill_prefix(index, row) {
            return false;
        }
    }
    for index in 0..targets as usize {
        let row = match cursor.take(TARGET_SIZE) {
            Some(row) => row,
            None => return false,
        };
        if !view.write_target(index, row) {
            return false;
        }
    }
    for index in 0..details as usize {
        let row = match cursor.take(detail_bytes) {
            Some(row) => row,
            None => return false,
        };
        if !view.write_detail_prefix(index, row) {
            return false;
        }
    }
    valid_view(view)
}

#[derive(Copy, Clone)]
enum Format {
    Current(u32),
    Old,
    Previous,
    Legacy,
}

impl Format {
    fn record_size(self) -> usize {
        match self {
            Format::Old => OLD_RECORD_SIZE,
            Format::Previous => PREVIOUS_RECORD_SIZE,
            Format::Legacy => LEGACY_RECORD_SIZE,
            Format::Current(_) => 0,
        }
    }
}

fn normalize(input: &[u8], output: &mut Output, workspace: &mut [u8]) -> Result<usize, i32> {
    if input.len() < 16 {
        return Err(DR_HISTORY_INVALID_FORMAT);
    }
    if input.len() > DR_HISTORY_MAX_BYTES {
        return Err(DR_HISTORY_TOO_LARGE);
    }
    if workspace.len() < DR_HISTORY_WORKSPACE_SIZE {
        return Err(DR_HISTORY_WORKSPACE_TOO_SMALL);
    }
    let magic = read_u32(input, 0);
    let version = read_u32(input, 4);
    let count = read_u32(input, 8);
    let expected_checksum = read_u32(input, 12);
    if count as usize > MAX_RECORDS {
        return Err(DR_HISTORY_INVALID_FORMAT);
    }
    let format = if magic == CURRENT_MAGIC && (1..=CURRENT_VERSION).contains(&version) {
        Format::Current(version)
    } else if magic == OLD_MAGIC && version as usize == OLD_RECORD_SIZE {
        Format::Old
    } else if magic == PREVIOUS_MAGIC && version as usize == PREVIOUS_RECORD_SIZE {
        Format::Previous
    } else if magic == LEGACY_MAGIC && version as usize == LEGACY_RECORD_SIZE {
        Format::Legacy
    } else {
        return Err(DR_HISTORY_INVALID_FORMAT);
    };
    if !matches!(format, Format::Current(_)) {
        let expected_size =
            16u64.wrapping_add((count as u64).wrapping_mul(format.record_size() as u64));
        if expected_size != input.len() as u64 {
            return Err(DR_HISTORY_INVALID_FORMAT);
        }
    }

    let mut header = [0u8; 16];
    write_u32(&mut header, 0, CURRENT_MAGIC);
    write_u32(&mut header, 4, CURRENT_VERSION);
    write_u32(&mut header, 8, count);
    output.put(&header)?;
    let payload =
        subslice(input, 16, input.len().wrapping_sub(16)).ok_or(DR_HISTORY_INVALID_FORMAT)?;
    let mut cursor = Cursor::new(payload);
    let (mut view, mut scratch) = workspace_parts(workspace)?;
    let mut ids = [0u64; MAX_RECORDS];

    for record_index in 0..count as usize {
        match format {
            Format::Current(current_version) => {
                let source_metadata = match cursor.take(RECORD_HEADER_SIZE) {
                    Some(metadata) => metadata,
                    None => return Err(DR_HISTORY_INVALID_DATA),
                };
                let mut metadata = [0u8; RECORD_HEADER_SIZE];
                if !copy_exact(&mut metadata, source_metadata) {
                    return Err(DR_HISTORY_INVALID_DATA);
                }
                output.put(&metadata)?;
                if !read_current_view(&mut cursor, current_version, &mut view) {
                    return Err(DR_HISTORY_INVALID_DATA);
                }
                let first_players = view.players;
                let first_pets = view.pets;
                write_view(output, &view)?;
                if !read_current_view(&mut cursor, current_version, &mut view) {
                    return Err(DR_HISTORY_INVALID_DATA);
                }
                write_view(output, &view)?;
                if !valid_record_metadata(&metadata, first_players, first_pets) {
                    return Err(DR_HISTORY_INVALID_DATA);
                }
                let id = read_u64(&metadata, 0);
                *ids.get_mut(record_index).ok_or(DR_HISTORY_INVALID_DATA)? = id;
            }
            Format::Old | Format::Previous => {
                let record_size = format.record_size();
                let source_record = match cursor.take(record_size) {
                    Some(record) => record,
                    None => return Err(DR_HISTORY_INVALID_DATA),
                };
                let source_metadata = subslice(source_record, 0, RECORD_HEADER_SIZE)
                    .ok_or(DR_HISTORY_INVALID_DATA)?;
                let mut metadata = [0u8; RECORD_HEADER_SIZE];
                if !copy_exact(&mut metadata, source_metadata) {
                    return Err(DR_HISTORY_INVALID_DATA);
                }
                output.put(&metadata)?;
                let view_size = if matches!(format, Format::Old) {
                    OLD_VIEW_SIZE
                } else {
                    PREVIOUS_VIEW_SIZE
                };
                let with_pets = matches!(format, Format::Old);
                let first_source = subslice(source_record, RECORD_HEADER_SIZE, view_size)
                    .ok_or(DR_HISTORY_INVALID_DATA)?;
                if !convert_fixed_view(&mut view, first_source, with_pets, &mut scratch) {
                    return Err(DR_HISTORY_INVALID_DATA);
                }
                let first_players = view.players;
                let first_pets = view.pets;
                write_view(output, &view)?;
                let taken = RECORD_HEADER_SIZE.wrapping_add(view_size);
                let taken_source =
                    subslice(source_record, taken, view_size).ok_or(DR_HISTORY_INVALID_DATA)?;
                if !convert_fixed_view(&mut view, taken_source, with_pets, &mut scratch) {
                    return Err(DR_HISTORY_INVALID_DATA);
                }
                write_view(output, &view)?;
                if !valid_record_metadata(&metadata, first_players, first_pets) {
                    return Err(DR_HISTORY_INVALID_DATA);
                }
                let id = read_u64(&metadata, 0);
                *ids.get_mut(record_index).ok_or(DR_HISTORY_INVALID_DATA)? = id;
            }
            Format::Legacy => {
                let source_record = match cursor.take(LEGACY_RECORD_SIZE) {
                    Some(record) => record,
                    None => return Err(DR_HISTORY_INVALID_DATA),
                };
                let source_metadata = subslice(source_record, 0, RECORD_HEADER_SIZE)
                    .ok_or(DR_HISTORY_INVALID_DATA)?;
                let mut metadata = [0u8; RECORD_HEADER_SIZE];
                if !copy_exact(&mut metadata, source_metadata) {
                    return Err(DR_HISTORY_INVALID_DATA);
                }
                let legacy_flags = read_u32(&metadata, 24) | 4;
                write_u32(&mut metadata, 24, legacy_flags);
                output.put(&metadata)?;
                let legacy_source = subslice(source_record, RECORD_HEADER_SIZE, LEGACY_VIEW_SIZE)
                    .ok_or(DR_HISTORY_INVALID_DATA)?;
                if !convert_legacy_view(&mut view, legacy_source, &mut scratch) {
                    return Err(DR_HISTORY_INVALID_DATA);
                }
                let first_players = view.players;
                let first_pets = view.pets;
                write_view(output, &view)?;
                // Legacy records have no taken view; WriteHistory serializes
                // the default empty MeterView as a zeroed ViewHeader.
                output.put(&[0u8; VIEW_HEADER_SIZE])?;
                if !valid_record_metadata(&metadata, first_players, first_pets) {
                    return Err(DR_HISTORY_INVALID_DATA);
                }
                let id = read_u64(&metadata, 0);
                *ids.get_mut(record_index).ok_or(DR_HISTORY_INVALID_DATA)? = id;
            }
        }
    }
    if cursor.remaining() != 0 {
        return Err(DR_HISTORY_INVALID_DATA);
    }
    if cursor.checksum != expected_checksum {
        return Err(DR_HISTORY_CHECKSUM);
    }
    for index in 0..count as usize {
        let current = ids.get(index).copied().ok_or(DR_HISTORY_INVALID_DATA)?;
        for previous in 0..index {
            let prior = ids.get(previous).copied().ok_or(DR_HISTORY_INVALID_DATA)?;
            if current == prior {
                return Err(DR_HISTORY_DUPLICATE);
            }
        }
    }
    output.finish()
}

fn ranges_overlap(a: *const u8, a_length: usize, b: *const u8, b_length: usize) -> bool {
    if a_length == 0 || b_length == 0 {
        return false;
    }
    let a_start = a as usize;
    let b_start = b as usize;
    let a_end = match a_start.checked_add(a_length) {
        Some(end) => end,
        None => return true,
    };
    let b_end = match b_start.checked_add(b_length) {
        Some(end) => end,
        None => return true,
    };
    a_start < b_end && b_start < a_end
}

/// Returns the exact number of bytes that must be supplied as `workspace`.
#[no_mangle]
pub extern "C" fn dr_history_workspace_size() -> usize {
    DR_HISTORY_WORKSPACE_SIZE
}

/// Returns the maximum complete input/output history size accepted by the ABI.
#[no_mangle]
pub extern "C" fn dr_history_max_bytes() -> usize {
    DR_HISTORY_MAX_BYTES
}

/// Normalize a complete history file into a version-5 history file.
///
/// `input` and `input_len` describe a readable buffer. `output` and
/// `output_capacity` describe a writable buffer. `workspace` and
/// `workspace_capacity` describe the fixed scratch buffer returned by
/// `dr_history_workspace_size`. The buffers and `output_len` must not overlap.
///
/// On a successful write, `output_len` receives the complete output size and
/// the return value is `DR_HISTORY_OK`. Passing `output == null` and
/// `output_capacity == 0` is a sizing query: validation and conversion still
/// run, nothing is written, and a valid input returns
/// `DR_HISTORY_OUTPUT_TOO_SMALL` with `output_len` set to the exact normalized
/// size. Other failures leave `output_len` zero.
///
/// # Safety
/// All non-null pointer/length pairs must describe live, accessible buffers for
/// the duration of the call, and `output_len` must be aligned and writable.
#[no_mangle]
pub unsafe extern "C" fn dr_history_normalize(
    input: *const u8,
    input_len: usize,
    output: *mut u8,
    output_capacity: usize,
    workspace: *mut u8,
    workspace_capacity: usize,
    output_len: *mut usize,
) -> i32 {
    if output_len.is_null() {
        return DR_HISTORY_INVALID_ARGUMENT;
    }
    let query = output.is_null() && output_capacity == 0;
    if input.is_null()
        || workspace.is_null()
        || (!query && output.is_null())
        || (output.is_null() && output_capacity != 0)
    {
        return DR_HISTORY_INVALID_ARGUMENT;
    }
    if input_len > isize::MAX as usize
        || output_capacity > isize::MAX as usize
        || workspace_capacity > isize::MAX as usize
        || input_len > DR_HISTORY_MAX_BYTES
    {
        return if input_len > DR_HISTORY_MAX_BYTES {
            DR_HISTORY_TOO_LARGE
        } else {
            DR_HISTORY_INVALID_ARGUMENT
        };
    }
    if workspace_capacity < DR_HISTORY_WORKSPACE_SIZE {
        return DR_HISTORY_WORKSPACE_TOO_SMALL;
    }
    let pointer_size = core::mem::size_of::<usize>();
    if ranges_overlap(input, input_len, workspace as *const u8, workspace_capacity)
        || ranges_overlap(input, input_len, output_len as *const u8, pointer_size)
        || ranges_overlap(
            workspace as *const u8,
            workspace_capacity,
            output_len as *const u8,
            pointer_size,
        )
        || (!query
            && (ranges_overlap(input, input_len, output as *const u8, output_capacity)
                || ranges_overlap(
                    output as *const u8,
                    output_capacity,
                    workspace as *const u8,
                    workspace_capacity,
                )
                || ranges_overlap(
                    output as *const u8,
                    output_capacity,
                    output_len as *const u8,
                    pointer_size,
                )))
    {
        return DR_HISTORY_INVALID_ARGUMENT;
    }
    unsafe {
        *output_len = 0;
    }
    let input_slice = unsafe { &*core::ptr::slice_from_raw_parts(input, input_len) };
    let workspace_slice =
        unsafe { &mut *core::ptr::slice_from_raw_parts_mut(workspace, workspace_capacity) };
    if query {
        let mut empty = [];
        let mut output = Output::counting(&mut empty);
        return match normalize(input_slice, &mut output, workspace_slice) {
            Ok(length) => {
                unsafe {
                    *output_len = length;
                }
                DR_HISTORY_OUTPUT_TOO_SMALL
            }
            Err(status) => status,
        };
    }
    let output_slice =
        unsafe { &mut *core::ptr::slice_from_raw_parts_mut(output, output_capacity) };
    let mut output = Output::new(output_slice);
    match normalize(input_slice, &mut output, workspace_slice) {
        Ok(length) => {
            unsafe {
                *output_len = length;
            }
            DR_HISTORY_OK
        }
        Err(status) => status,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::vec::Vec;

    fn metadata() -> [u8; RECORD_HEADER_SIZE] {
        let mut result = [0u8; RECORD_HEADER_SIZE];
        write_u64(&mut result, 0, 1);
        write_u64(&mut result, 8, 1);
        write_u64(&mut result, 16, 1);
        result
    }

    fn player() -> [u8; PLAYER_SIZE] {
        let mut result = [0u8; PLAYER_SIZE];
        write_u32(&mut result, 0, 1);
        result[4] = b'p';
        result
    }

    fn view_header(players: u32) -> [u8; VIEW_HEADER_SIZE] {
        let mut result = [0u8; VIEW_HEADER_SIZE];
        write_u32(&mut result, 0, players);
        result
    }

    fn seal(mut bytes: Vec<u8>, magic: u32, version: u32, count: u32) -> Vec<u8> {
        let checksum = fnv1a(&bytes[16..]);
        write_u32(&mut bytes, 0, magic);
        write_u32(&mut bytes, 4, version);
        write_u32(&mut bytes, 8, count);
        write_u32(&mut bytes, 12, checksum);
        bytes
    }

    fn file(body: &[u8]) -> Vec<u8> {
        let mut result = vec![0; 16];
        result.extend_from_slice(body);
        result
    }

    fn normalize_bytes(input: &[u8], capacity: usize) -> Result<Vec<u8>, i32> {
        let mut output = std::vec![0u8; capacity];
        let mut workspace = std::vec![0u8; DR_HISTORY_WORKSPACE_SIZE];
        let mut written = 0usize;
        let status = unsafe {
            dr_history_normalize(
                input.as_ptr(),
                input.len(),
                output.as_mut_ptr(),
                output.len(),
                workspace.as_mut_ptr(),
                workspace.len(),
                &mut written,
            )
        };
        if status != DR_HISTORY_OK {
            return Err(status);
        }
        output.truncate(written);
        Ok(output)
    }

    fn query(input: &[u8]) -> (i32, usize) {
        let mut workspace = std::vec![0u8; DR_HISTORY_WORKSPACE_SIZE];
        let mut written = 0usize;
        let status = unsafe {
            dr_history_normalize(
                input.as_ptr(),
                input.len(),
                core::ptr::null_mut(),
                0,
                workspace.as_mut_ptr(),
                workspace.len(),
                &mut written,
            )
        };
        (status, written)
    }

    #[test]
    fn all_variable_record_versions_converge_and_reject_truncation() {
        let mut expected = metadata().to_vec();
        expected.extend_from_slice(&view_header(1));
        expected.extend_from_slice(&player());
        expected.extend_from_slice(&view_header(0));
        let current = seal(file(&expected), CURRENT_MAGIC, CURRENT_VERSION, 1);
        for (version, width) in [(1, 128), (2, 144), (3, 160), (4, 160), (5, 160)] {
            let mut body = metadata().to_vec();
            body.extend_from_slice(&view_header(1));
            body.extend_from_slice(&player()[..width]);
            body.extend_from_slice(&view_header(0));
            let input = seal(file(&body), CURRENT_MAGIC, version, 1);
            assert_eq!(normalize_bytes(&input, 1024).unwrap(), current);
            body.pop();
            let short = seal(file(&body), CURRENT_MAGIC, version, 1);
            assert!(normalize_bytes(&short, 1024).is_err());
        }
    }

    #[test]
    fn old_fixed_record_preserves_player_in_both_views() {
        let mut record = vec![0; OLD_RECORD_SIZE];
        record[..RECORD_HEADER_SIZE].copy_from_slice(&metadata());
        for (index, id) in [(0, 3), (1, 7)] {
            let view = RECORD_HEADER_SIZE + index * OLD_VIEW_SIZE;
            write_u32(&mut record, view, 1);
            write_u32(&mut record, view + OLD_VIEW_PLAYERS, id);
            record[view + OLD_VIEW_PLAYERS + 4] = b'p';
        }
        let input = seal(file(&record), OLD_MAGIC, OLD_RECORD_SIZE as u32, 1);
        let output = normalize_bytes(&input, 1024).unwrap();
        let first = 16 + RECORD_HEADER_SIZE + VIEW_HEADER_SIZE;
        assert_eq!(read_u32(&output, first), 3);
        assert_eq!(read_u32(&output, first + PLAYER_SIZE + VIEW_HEADER_SIZE), 7);
    }

    #[test]
    fn sizing_query_matches_the_write_path() {
        let mut body = Vec::new();
        body.extend_from_slice(&metadata());
        body.extend_from_slice(&view_header(1));
        body.extend_from_slice(&player()[..128]);
        body.extend_from_slice(&view_header(0));
        let input = seal(file(&body), CURRENT_MAGIC, 1, 1);
        let (status, size) = query(&input);
        assert_eq!(status, DR_HISTORY_OUTPUT_TOO_SMALL);
        let output = normalize_bytes(&input, 4096).unwrap();
        assert_eq!(size, output.len());
        let mut invalid = input.clone();
        invalid[12] ^= 1;
        assert_eq!(query(&invalid), (DR_HISTORY_CHECKSUM, 0));
    }

    #[test]
    fn null_and_overlapping_buffers_are_rejected() {
        let mut body = Vec::new();
        body.extend_from_slice(&metadata());
        body.extend_from_slice(&view_header(1));
        body.extend_from_slice(&player());
        body.extend_from_slice(&view_header(0));
        let input = seal(file(&body), CURRENT_MAGIC, 5, 1);
        let mut workspace = std::vec![0u8; DR_HISTORY_WORKSPACE_SIZE];
        let mut written = 0usize;
        let status = unsafe {
            dr_history_normalize(
                input.as_ptr(),
                input.len(),
                core::ptr::null_mut(),
                1,
                workspace.as_mut_ptr(),
                workspace.len(),
                &mut written,
            )
        };
        assert_eq!(status, DR_HISTORY_INVALID_ARGUMENT);
        let status = unsafe {
            dr_history_normalize(
                input.as_ptr(),
                input.len(),
                input.as_ptr() as *mut u8,
                input.len(),
                workspace.as_mut_ptr(),
                workspace.len(),
                &mut written,
            )
        };
        assert_eq!(status, DR_HISTORY_INVALID_ARGUMENT);
    }

    #[test]
    fn version_five_round_trip_is_byte_exact() {
        let mut body = Vec::new();
        body.extend_from_slice(&metadata());
        body.extend_from_slice(&view_header(1));
        body.extend_from_slice(&player());
        body.extend_from_slice(&view_header(0));
        let input = seal(file(&body), CURRENT_MAGIC, 5, 1);
        let output = normalize_bytes(&input, 4096).unwrap();
        assert_eq!(output, input);
    }

    #[test]
    fn version_one_player_is_expanded_and_zero_filled() {
        let mut body = Vec::new();
        body.extend_from_slice(&metadata());
        body.extend_from_slice(&view_header(1));
        body.extend_from_slice(&player()[..128]);
        body.extend_from_slice(&view_header(0));
        let input = seal(file(&body), CURRENT_MAGIC, 1, 1);
        let output = normalize_bytes(&input, 4096).unwrap();
        assert_eq!(output.len(), input.len() + 32);
        assert_eq!(read_u32(&output, 4), 5);
        let start = 16 + RECORD_HEADER_SIZE + VIEW_HEADER_SIZE;
        assert_eq!(&output[start..start + 128], &player()[..128]);
        assert!(output[start + 128..start + PLAYER_SIZE]
            .iter()
            .all(|&byte| byte == 0));
    }

    #[test]
    fn legacy_record_gets_flag_and_empty_taken_view() {
        let mut record = std::vec![0u8; LEGACY_RECORD_SIZE];
        record[..RECORD_HEADER_SIZE].copy_from_slice(&metadata());
        write_u32(&mut record, RECORD_HEADER_SIZE, 1);
        let old_player = RECORD_HEADER_SIZE + LEGACY_VIEW_PLAYERS;
        let mut legacy_player = std::vec![0u8; LEGACY_PLAYER_SIZE];
        write_u32(&mut legacy_player, 0, 1);
        legacy_player[4] = b'l';
        record[old_player..old_player + LEGACY_PLAYER_SIZE].copy_from_slice(&legacy_player);
        let input = seal(file(&record), LEGACY_MAGIC, LEGACY_RECORD_SIZE as u32, 1);
        let output = normalize_bytes(&input, 4096).unwrap();
        assert_eq!(
            output.len(),
            16 + RECORD_HEADER_SIZE + VIEW_HEADER_SIZE + PLAYER_SIZE + VIEW_HEADER_SIZE
        );
        assert_eq!(read_u32(&output, 16 + 24), 4);
        assert_eq!(read_u32(&output, 4), 5);
        let taken = 16 + RECORD_HEADER_SIZE + VIEW_HEADER_SIZE + PLAYER_SIZE;
        assert!(output[taken..taken + VIEW_HEADER_SIZE]
            .iter()
            .all(|&byte| byte == 0));
    }

    #[test]
    fn previous_rows_aggregate_and_saturate() {
        let mut record = std::vec![0u8; PREVIOUS_RECORD_SIZE];
        record[..RECORD_HEADER_SIZE].copy_from_slice(&metadata());
        let view = RECORD_HEADER_SIZE;
        write_u32(&mut record, view, 1);
        let old_player = view + OLD_VIEW_PLAYERS;
        write_u32(&mut record, old_player, 1);
        record[old_player + 4] = b'p';
        write_u32(&mut record, old_player + 88, 2);
        for (index, damage, dps, hits) in [(0usize, 10.0, 1.0, u32::MAX), (1, 5.0, 2.0, 2)] {
            let skill = old_player + 92 + index * OLD_SKILL_SIZE;
            record[skill..skill + 2].copy_from_slice(b"a\0");
            record[skill + 80..skill + 85].copy_from_slice(b"fire\0");
            record[skill + 96..skill + 102].copy_from_slice(b"spell\0");
            write_f64(&mut record, skill + 120, damage);
            write_f64(&mut record, skill + 128, dps);
            write_u32(&mut record, skill + 136, hits);
            record[skill + 140..skill + 147].copy_from_slice(b"target\0");
            write_u64(&mut record, skill + 204, 7);
        }
        let input = seal(
            file(&record),
            PREVIOUS_MAGIC,
            PREVIOUS_RECORD_SIZE as u32,
            1,
        );
        let output = normalize_bytes(&input, 4096).unwrap();
        let view = 16 + RECORD_HEADER_SIZE;
        assert_eq!(read_u32(&output, view + 16), 1);
        assert_eq!(read_u32(&output, view + 20), 1);
        assert_eq!(read_u32(&output, view + 24), 1);
        let player = view + VIEW_HEADER_SIZE;
        assert_eq!(read_u32(&output, player + 88), 1);
        assert_eq!(read_u32(&output, player + 96), 1);
        let skill = player + PLAYER_SIZE;
        assert_eq!(read_f64(&output, skill + 120), 15.0);
        assert_eq!(read_f64(&output, skill + 128), 3.0);
        assert_eq!(read_u32(&output, skill + 136), u32::MAX);
        assert_eq!(read_u64(&output, skill + 172), 1);
        let target = skill + SKILL_SIZE;
        assert_eq!(read_u64(&output, target), 7);
        assert_eq!(read_f64(&output, target + 72), 15.0);
        assert_eq!(read_u32(&output, target + 88), u32::MAX);
        assert_eq!(read_u32(&output, target + 96), 1);
        let detail = target + TARGET_SIZE;
        assert_eq!(read_u32(&output, detail), 0);
        assert_eq!(read_f64(&output, detail + 4), 15.0);
        assert_eq!(read_u32(&output, detail + 12), u32::MAX);
    }

    #[test]
    fn checksum_and_duplicate_records_are_rejected() {
        let mut body = Vec::new();
        body.extend_from_slice(&metadata());
        body.extend_from_slice(&view_header(1));
        body.extend_from_slice(&player());
        body.extend_from_slice(&view_header(0));
        let input = seal(file(&body), CURRENT_MAGIC, 5, 1);
        let mut bad_checksum = input.clone();
        bad_checksum[12] ^= 1;
        assert_eq!(
            normalize_bytes(&bad_checksum, 4096),
            Err(DR_HISTORY_CHECKSUM)
        );

        let mut duplicate_body = Vec::new();
        for _ in 0..2 {
            duplicate_body.extend_from_slice(&body);
        }
        let duplicate = seal(file(&duplicate_body), CURRENT_MAGIC, 5, 2);
        assert_eq!(normalize_bytes(&duplicate, 4096), Err(DR_HISTORY_DUPLICATE));
    }
}
