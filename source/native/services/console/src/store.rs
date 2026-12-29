//! The signed catalogue is public. Trust is rooted in the image, never the file.
use super::{offload, Command, Reply};
use core::fmt::{self, Write};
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
    fn lab_store(index: u32, op: u32, versions: *mut u32, status: *mut u8, cap: u32) -> i32;
}

// Match the host's installed/available pairs. TinyCC is an optional fifth
// row outside the signed catalogue. A four-row host leaves its pair zero.
const APPS: [&str; 5] = ["elapsed", "counter", "alc255", "hdafilter", "tinycc"];

pub(super) fn parse(s: &str) -> Command {
    let mut parts = s.split_ascii_whitespace().skip(1);
    match (parts.next(), parts.next(), parts.next()) {
        (None | Some("list"), None, None) => Command::Store(0, 0),
        (Some("refresh"), None, None) => Command::Store(0, 3),
        (Some(op @ ("install" | "update" | "remove")), Some(name), None) => {
            let Some(index) = APPS.iter().position(|&app| app == name) else {
                return Command::Unknown;
            };
            Command::Store(index as u8, if op == "remove" { 2 } else { 1 })
        }
        _ => Command::Unknown,
    }
}

pub(super) async fn answer(index: u8, op: u8, out: &mut Reply) -> fmt::Result {
    let mut versions = [0u32; APPS.len() * 2];
    let mut status = [0u8; 96];
    let ok = unsafe {
        offload(|| lab_store(index.into(), op.into(), versions.as_mut_ptr(), status.as_mut_ptr(),
                            status.len() as u32)).await
    };
    out.status = (ok == 0) as u32;
    let end = status.iter().position(|b| *b == 0).unwrap_or(status.len());
    writeln!(out, "{}\r", core::str::from_utf8(&status[..end]).unwrap_or("Store unavailable"))?;
    for (app, pair) in APPS.into_iter().zip(versions.chunks_exact(2)) {
        if app == "tinycc" && pair[1] == 0 { continue; }
        write!(out, "{app} | installed ")?;
        if pair[0] == 0 { out.write_str("none")? } else { write!(out, "v{}", pair[0])? };
        if pair[1] == 0 { out.write_str(" | offline\r\n")? }
        else { writeln!(out, " | available v{}\r", pair[1])? };
    }
    Ok(())
}
