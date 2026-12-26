#[no_mangle]
pub extern "C" fn dr_health(threshold: u32, intensity: u32) -> bool {
    (1..=99).contains(&threshold) && (10..=90).contains(&intensity) && intensity.is_multiple_of(5)
}
// The stream adapter supplies the version followed by exactly version+4 values.
#[no_mangle]
pub extern "C" fn dr_settings(fields: &mut [u32; 11], count: usize) -> bool {
    let version = fields[0];
    if !(1..=6).contains(&version)
        || count != version as usize + 5
        || !dr_health(fields[2], fields[3])
    {
        return false;
    }
    for (i, v) in fields.iter_mut().enumerate().skip(1) {
        if i >= count {
            *v = u32::from(i >= 8)
        }
        if !matches!(i, 2 | 3) && *v > 1 {
            return false;
        }
    }
    true
}
#[test]
fn legacy_defaults() {
    for version in 1..=6 {
        let mut fields = [version, 1, 30, 45, 1, 0, 0, 0, 0, 0, 0];
        let count = version as usize + 5;
        assert!(!dr_settings(&mut fields, count - 1));
        assert!(dr_settings(&mut fields, count));
        assert_eq!(
            &fields[6..],
            &[
                0,
                0,
                (version < 4) as u32,
                (version < 5) as u32,
                (version < 6) as u32
            ]
        );
    }
}
