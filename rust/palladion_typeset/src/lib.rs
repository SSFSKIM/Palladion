//! Stub from K0: the C interface's shape is K3's to define (C1 FD13, contract Y6).

/// The version of the C interface; bumped by K3 whenever the header changes.
#[unsafe(no_mangle)]
pub extern "C" fn pld_typeset_abi_version() -> u32 {
    1
}

/// Length in bytes of a UTF-8 buffer, or -1 when it is not valid UTF-8. Exercises
/// a pointer crossing the boundary and a panic caught before it unwinds into C.
#[unsafe(no_mangle)]
pub extern "C" fn pld_typeset_utf8_len(ptr: *const u8, len: usize) -> i64 {
    std::panic::catch_unwind(|| {
        let bytes = if len == 0 { &[][..] } else { unsafe { std::slice::from_raw_parts(ptr, len) } };
        std::str::from_utf8(bytes).map(|s| s.len() as i64).unwrap_or(-1)
    })
    .unwrap_or(-2)
}
