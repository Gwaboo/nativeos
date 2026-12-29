use super::*;
unsafe extern "C" {
    fn lab_boot_read(kind: u32, id: u32, b: *mut u8, cap: u32, attr: *mut u32) -> i32;
    fn lab_boot_write(kind: u32, b: *const u8, len: u32) -> i32;
}
fn read(kind: u32, id: u32, b: &mut [u8]) -> i32 {
    let mut attr = 0;
    unsafe { lab_boot_read(kind, id, b.as_mut_ptr(), b.len() as u32, &mut attr) }
}
fn hex(s: &str) -> Option<u16> {
    if s.len() != 4 || !s.bytes().all(|b| b.is_ascii_hexdigit()) {
        return None;
    }
    u16::from_str_radix(s, 16).ok()
}
fn entry(id: u16, out: &mut Reply) {
    let mut b = [0; 4096];
    let n = read(3, id.into(), &mut b);
    if n < 6 {
        let _ = writeln!(out, "Boot{:04X} unavailable\r", id);
        return;
    }
    let _ = write!(
        out,
        "Boot{:04X} {} ",
        id,
        if b[0] & 1 != 0 { "active" } else { "inactive" }
    );
    for pair in b[6..n as usize].chunks_exact(2) {
        let c = u16::from_le_bytes([pair[0], pair[1]]);
        if c == 0 {
            break;
        }
        let _ = out.write_char(if (32..127).contains(&c) {
            c as u8 as char
        } else {
            '?'
        });
        if out.len + 512 >= out.bytes.len() {
            break;
        }
    }
    let _ = writeln!(out, "\r");
}
fn list_ids(label: &str, ids: &[u8], out: &mut Reply) -> fmt::Result {
    out.write_str(label)?;
    if ids.is_empty() {
        return out.write_str(" unset\r\n");
    }
    for pair in ids.chunks_exact(2) {
        write!(out, " {:04X}", u16::from_le_bytes([pair[0], pair[1]]))?;
    }
    out.write_str("\r\n")
}
pub fn answer(line: &[u8], out: &mut Reply) -> fmt::Result {
    let s = core::str::from_utf8(line).unwrap_or("");
    let args = s.split_ascii_whitespace().skip(1);
    let mut args = args.peekable();
    let cmd = args.next().unwrap_or("list");
    if matches!(cmd, "order" | "next" | "clear-next") {
        let kind = if cmd == "order" { 0 } else { 1 };
        let mut data = [0; 128];
        let mut n = 0;
        for token in args {
            let Some(id) = hex(token) else {
                out.status = 1;
                return out.write_str("Use four hexadecimal digits per entry.\r\n");
            };
            if cmd == "clear-next" || n + 2 > data.len() {
                out.status = 1;
                return out.write_str("Invalid argument count.\r\n");
            }
            data[n..n + 2].copy_from_slice(&id.to_le_bytes());
            n += 2;
        }
        if (cmd == "order" && n == 0) || (cmd == "next" && n != 2) {
            out.status = 1;
            return out.write_str("Use boot order 0000 0001 or boot next 0000.\r\n");
        }
        let r = unsafe { lab_boot_write(kind, data.as_ptr(), n as u32) };
        if r != 0 {
            out.status = 1;
            return writeln!(out, "Boot variable update failed ({r}).\r");
        }
        // The C adapter already verified this variable, including its
        // attributes or absence. Avoid a second inventory of every Boot####.
        out.write_str("Written and read-back verified.\r\n")?;
        let label = if kind == 0 { "BootOrder" } else { "BootNext" };
        return list_ids(label, &data[..n], out);
    } else if cmd == "entry" {
        let Some(id) = args.next().and_then(hex) else {
            out.status = 1;
            return out.write_str("Use boot entry 0000.\r\n");
        };
        entry(id, out);
        return Ok(());
    } else if !matches!(cmd, "list" | "verify") {
        out.status = 1;
        return out
            .write_str("boot [list|verify|entry XXXX|order XXXX ...|next XXXX|clear-next]\r\n");
    }
    let mut b = [0; 128];
    for (kind, label) in [(2, "BootCurrent"), (1, "BootNext"), (0, "BootOrder")] {
        let n = read(kind, 0, &mut b);
        if n == -1 {
            list_ids(label, &[], out)?;
            continue;
        }
        if n <= 0 || n & 1 != 0 {
            writeln!(out, "{label} unavailable\r")?;
            continue;
        }
        list_ids(label, &b[..n as usize], out)?;
        if kind == 0 {
            for pair in b[..n as usize].chunks_exact(2) {
                if out.len + 512 >= out.bytes.len() {
                    break;
                }
                entry(u16::from_le_bytes([pair[0], pair[1]]), out);
            }
        }
    }
    Ok(())
}
