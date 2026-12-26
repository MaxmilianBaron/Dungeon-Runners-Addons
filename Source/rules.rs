#![cfg_attr(not(test), no_std)]
#[path = "Rules/bank.rs"]
mod bank;
#[path = "Rules/character.rs"]
mod character;
#[path = "Rules/history.rs"]
mod history;
#[path = "Rules/history_codec.rs"]
mod history_codec;
#[path = "Rules/json.rs"]
pub(crate) mod json;
#[path = "Rules/layout.rs"]
mod layout;
#[path = "Rules/leaderboard.rs"]
mod leaderboard;
#[path = "Rules/loadout.rs"]
mod loadout;
#[path = "Rules/meter.rs"]
mod meter;
#[path = "Rules/movement.rs"]
mod movement;
// All buffers are borrowed for one synchronous call. No ownership crosses the ABI.
#[path = "Rules/equipment.rs"]
mod equipment;
#[path = "Rules/finder.rs"]
mod finder;
#[path = "Rules/rolls.rs"]
mod rolls;
#[path = "Rules/settings.rs"]
mod settings;
#[path = "Rules/text.rs"]
mod text;
#[path = "Rules/timers.rs"]
mod timers;
#[path = "Rules/trade.rs"]
mod trade;
#[path = "Rules/trade_codec.rs"]
mod trade_codec;
#[path = "Rules/watch_codec.rs"]
mod watch_codec;
#[cfg(test)]
mod tests {
    use super::{bank::*, loadout::dr_space, trade::dr_trade_key};
    #[test]
    fn bag_placement_matches_cell_scan() {
        for bits in 0u32..4096 {
            let mut rows = [0; 32];
            for (i, row) in rows.iter_mut().take(3).enumerate() {
                *row = (bits >> (4 * i)) & 15;
            }
            for h in 1..=3 {
                for w in 1..=4 {
                    let expected = (0..12).find(|i| {
                        i % 4 + w <= 4
                            && i / 4 + h <= 3
                            && (0..h).all(|y| (0..w).all(|x| bits & (1 << (i + y * 4 + x)) == 0))
                    });
                    assert_eq!(
                        dr_space(&rows, 4, 3, w, h),
                        expected.map_or(-1, |i| i as i32)
                    );
                }
            }
        }
        assert_eq!(dr_space(&[0; 32], 32, 32, 32, 32), 0);
        assert_eq!(dr_space(&[1; 32], 32, 32, 32, 32), -1);
    }
    #[test]
    fn bank_bounds_and_order() {
        let cells = [-1, 4, 5, -1];
        let fits = |x, y, w, h, id| unsafe { dr_fits(cells.as_ptr(), 2, 2, x, y, w, h, id) };
        assert!(fits(0, 0, 2, 1, 4));
        assert!(!fits(0, 0, 2, 2, 4));
        assert!(!fits(u32::MAX, 0, 1, 1, -1));
        assert_eq!(
            [5, 6, 8, 2, 7].map(|s| dr_equipment_order(s)),
            [0, 1, 2, 3, 4]
        );
        assert_eq!(
            [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11].map(|s| dr_bank_category(s)),
            [6, 2, 5, 1, 1, 5, 5, 5, 5, 6, 4, 3]
        );
    }
    #[test]
    fn auction_keys() {
        for b in 0..=255u8 {
            let byte = [b];
            assert_eq!(
                unsafe { dr_trade_key(byte.as_ptr(), 1, true) },
                b"0123456789abcdef".contains(&b)
            );
            assert_eq!(
                unsafe { dr_trade_key(byte.as_ptr(), 1, false) },
                b"abcdefghijklmnopqrstuvwxyz0123456789_.-".contains(&b)
            );
        }
    }
}
