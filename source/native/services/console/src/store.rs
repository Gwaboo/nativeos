//! The signed catalogue is public. Trust is rooted in the image, never the file.
use super::{offload, Command, Reply};
use zssh::ed25519_dalek::{Signature, VerifyingKey};

/// # Safety
/// The caller holds immutable 32-byte public key and 336-byte manifest buffers.
#[no_mangle]
pub unsafe extern "C" fn native_manifest_valid(root: *const [u8; 32], data: *const [u8; 336]) -> i32 {
    unsafe { verify(&*root, &*data) }
}

/// # Safety
/// The caller holds immutable 32-byte public key and 416-byte manifest buffers.
#[no_mangle]
pub unsafe extern "C" fn native_manifest_v3_valid(root: *const [u8; 32], data: *const [u8; 416]) -> i32 {
    unsafe { verify(&*root, &*data) }
}

fn verify(root: &[u8; 32], manifest: &[u8]) -> i32 {
    let Ok(key) = VerifyingKey::from_bytes(root) else { return 0 };
    let (message, signed) = manifest.split_at(manifest.len() - 64);
    let Ok(signature) = Signature::from_slice(signed) else { return 0 };
    key.verify_strict(message, &signature).is_ok() as i32
}

unsafe extern "C" {
    fn lab_store_parse(s: *const u8, n: usize, index: *mut u8) -> i32;
    fn lab_store(index: u32, op: u32, dst: *mut u8, cap: u32) -> i32;
}

pub(super) fn parse(args: &str) -> Command<'static> {
    let mut index = 0;
    match unsafe { lab_store_parse(args.as_ptr(), args.len(), &mut index) } {
        op @ 0..=3 => Command::Store(index, op as u8),
        _ => Command::Unknown,
    }
}

pub(super) async fn answer(index: u8, op: u8, out: &mut Reply) {
    let n = unsafe {
        offload(|| lab_store(index.into(), op.into(), out.bytes.as_mut_ptr(), out.bytes.len() as u32)).await
    };
    out.finish_report(n);
}
