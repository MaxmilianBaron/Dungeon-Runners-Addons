#[repr(C)]
pub struct Text {
    pub(super) data: *const u8,
    pub(super) len: usize,
}
impl Text {
    pub(super) fn bytes(&self) -> &[u8] {
        if self.len == 0 {
            return &[];
        }
        // The native string remains alive for the duration of the call.
        unsafe { core::slice::from_raw_parts(self.data, self.len) }
    }
}
