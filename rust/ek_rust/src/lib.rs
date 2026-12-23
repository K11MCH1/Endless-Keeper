//! Incrementally refresh an engine-owned snapshot, copying even newly blank pages.
//! Keep arbitrary C object representations (including padding) out of Rust values.
use std::{ffi::c_void, mem::MaybeUninit, ptr};

extern "C" {
    fn memcmp(a: *const c_void, b: *const c_void, size: usize) -> i32;
}

/// # Safety
/// Two disjoint, valid n-byte regions. The caller must hold the source stable
/// and grant exclusive access to dst and ceil(n/4096) page markers until
/// return. A clear marker guarantees the corresponding dst page is zero.
#[no_mangle]
pub unsafe extern "C" fn ek_snapshot_pages(dst: *mut MaybeUninit<u8>, src: *const MaybeUninit<u8>,
                                           n: usize, used: *mut u8) -> usize {
    static ZERO: [u8; 4096] = [0; 4096];
    let mut copied = 0;
    for at in (0..n).step_by(4096) {
        let len = (n - at).min(4096);
        let (a, b) = (src.add(at), dst.add(at));
        let marker = used.add(at / 4096);
        let previous = if *marker == 0 { ZERO.as_ptr().cast() } else { b.cast() };
        if memcmp(a.cast(), previous, len) != 0 {
            *marker = 1;
            ptr::copy_nonoverlapping(a, b, len);
            copied += len;
        }
    }
    copied
}

#[test]
fn refresh() {
    for n in [0, 1, 4095, 4096, 4097, 8192, 2097153] {
        let mut live = vec![0_u8; n];
        let mut mirror = live.clone();
        let mut used = vec![0; n.div_ceil(4096)];
        for step in 0..6 {
            if n > 0 { live[n - 1] = [0, 4, 4, 0, 8, 0][step]; }
            let bytes = unsafe { ek_snapshot_pages(mirror.as_mut_ptr().cast(), live.as_ptr().cast(), n, used.as_mut_ptr()) };
            assert_eq!(mirror, live);
            assert_eq!(bytes, if n == 0 || step == 0 || step == 2 { 0 } else { (n - 1) % 4096 + 1 });
        }
    }
}
