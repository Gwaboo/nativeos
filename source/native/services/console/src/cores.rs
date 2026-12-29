use super::*;
unsafe extern "C" {
    fn lab_core(id: u32, op: u32, data: *mut u64, ticket: *mut u64) -> i32;
}
pub fn parse(s: &str) -> Command<'static> {
    let mut parts = s.split_ascii_whitespace();
    parts.next();
    let id = match parts.next() {
        Some("0") => 0,
        Some("1") => 1,
        Some("2") => 2,
        Some("3") => 3,
        _ => return Command::Core(255, 0),
    };
    let action = match (parts.next(), parts.next(), parts.next()) {
        (Some("status") | None, None, None) => 0,
        (Some("start"), None | Some("xorshift"), None) => 1,
        (Some("start"), Some("fir"), None) => 2,
        (Some("benchmark"), None, None) => 3,
        (Some("stop"), None, None) => 4,
        _ => return Command::Core(255, 0),
    };
    Command::Core(id, action)
}
pub async fn answer(id: u8, op: u8, out: &mut Reply) -> fmt::Result {
    if id == 255 {
        out.status = 2;
        return out.write_str(
            "Use cores or core 1..3 start [xorshift|fir], benchmark, status or stop.\r\n",
        );
    }
    if id == 0 && op != 0 {
        out.status = 2;
        return out.write_str("Core 0 runs the console and cannot take jobs.\r\n");
    }
    if id == 4 {
        for k in 0..4 {
            one(k, 0, out).await?;
        }
        return Ok(());
    }
    one(id, op, out).await
}

async fn one(id: u8, op: u8, out: &mut Reply) -> fmt::Result {
    let mut v = [0u64; 9];
    let mut ticket = [0u64; 2];
    let rc = core::future::poll_fn(|_| {
        let n = unsafe { lab_core(id as u32, op as u32, v.as_mut_ptr(), ticket.as_mut_ptr()) };
        if n == 2 { core::task::Poll::Pending } else { core::task::Poll::Ready(n) }
    }).await;
    match rc {
        1 => (),
        code => {
            out.status = 1;
            let reason = match code {
                -1 => "busy, stop the current job first",
                -2 => "command timed out, check status",
                _ => "unavailable",
            };
            return writeln!(out, "Core {id} | {reason}\r");
        }
    }
    let name = match (id, v[2]) {
        (0, _) => "console",
        (_, 1) => "xorshift",
        (_, 2) => "FIR filter",
        (_, 3) => "benchmark",
        _ => "idle",
    };
    writeln!(out, "Core {id} | APIC {} | {name} | {}% load\r", v[1], v[0])?;
    if v[3] != 0 && v[8] > 0 {
        let job = match v[3] {
            1 => "Xorshift",
            2 => "FIR",
            _ => "Benchmark",
        };
        let ms = (v[5] / v[8]) * 1000 + (v[5] % v[8]) * 1000 / v[8];
        let ns = (v[6] / v[8]) * 1_000_000_000
            + ((v[6] % v[8]) as u128 * 1_000_000_000 / v[8] as u128) as u64;
        write!(out, "  {job} | {} samples | {ms} ms", v[4])?;
        if ms > 0 {
            let rate = (v[4] / ms) * 1000 + (v[4] % ms) * 1000 / ms;
            write!(out, " | {rate} samples/s")?;
        }
        writeln!(
            out,
            " | longest 1024-sample block {ns} ns | result {:08x}\r",
            v[7]
        )?;
    }
    if op == 3 {
        writeln!(out, "  Runs for 1 second. Read with core {id} status.\r")?;
    }
    Ok(())
}
