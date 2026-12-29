//! The signed catalogue is public. Trust is rooted in the image, never the file.
use super::{offload, Command, Reply};
use core::fmt::{self, Write};
use zssh::ed25519_dalek::{Signature, VerifyingKey};

/// # Safety
/// The caller holds immutable 32-byte public key and 336-byte manifest buffers.
#[no_mangle]
pub unsafe extern "C" fn native_manifest_valid(root: *const [u8; 32], data: *const [u8; 336]) -> i32 {
    let Ok(key) = VerifyingKey::from_bytes(unsafe { &*root }) else { return 0 };
    let manifest = unsafe { &*data };
    let Ok(signature) = Signature::from_slice(&manifest[272..]) else { return 0 };
    key.verify_strict(&manifest[..272], &signature).is_ok() as i32
}

unsafe extern "C" {
    fn lab_store(index: u32, op: u32, versions: *mut u32, status: *mut u8, cap: u32) -> i32;
}

pub(super) fn parse(s: &str) -> Command {
    let mut parts = s.split_ascii_whitespace().skip(1);
    match (parts.next(), parts.next(), parts.next()) {
        (None | Some("list"), None, None) => Command::Store(0, 0),
        (Some("refresh"), None, None) => Command::Store(0, 3),
        (Some(op @ ("install" | "update" | "remove")), Some(name), None) => {
            let index = match name {
                "elapsed" => 0,
                "counter" => 1,
                "alc255" => 2,
                _ => return Command::Unknown,
            };
            Command::Store(index, if op == "remove" { 2 } else { 1 })
        }
        _ => Command::Unknown,
    }
}

pub(super) async fn answer(index: u8, op: u8, out: &mut Reply) -> fmt::Result {
    let mut versions = [0u32; 6];
    let mut status = [0u8; 96];
    let ok = unsafe {
        offload(|| lab_store(index.into(), op.into(), versions.as_mut_ptr(), status.as_mut_ptr(),
                            status.len() as u32)).await
    };
    out.status = (ok == 0) as u32;
    let end = status.iter().position(|b| *b == 0).unwrap_or(status.len());
    writeln!(out, "{}\r", core::str::from_utf8(&status[..end]).unwrap_or("Store unavailable"))?;
    for (app, pair) in ["elapsed", "counter", "alc255"].into_iter().zip(versions.chunks_exact(2)) {
        write!(out, "{app} | installed ")?;
        if pair[0] == 0 { out.write_str("none")? } else { write!(out, "v{}", pair[0])? };
        if pair[1] == 0 { out.write_str(" | offline\r\n")? }
        else { writeln!(out, " | available v{}\r", pair[1])? };
    }
    Ok(())
}
