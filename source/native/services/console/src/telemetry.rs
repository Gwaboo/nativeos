use super::*;

unsafe extern "C" {
    fn lab_cpu_count() -> u8;
    fn lab_core_reply(id: u32, op: u32, brief: i32, ticket: *mut [u64; 2], dst: *mut u8, cap: u32) -> i32;
    fn lab_monitor(mode: u32, first: i32, counters: *mut [u64; 13], dst: *mut u8, cap: u32) -> i32;
    fn lab_sample_cancel();
    fn lab_clock_reply(mhz: u32, state: *mut [u32; 4], until: *mut u64, dst: *mut u8, cap: u32) -> i32;
}

// The first five selectors are the CPU sampler modes. Keep the observer
// allowlist explicit even when a new readout is added.
#[derive(Clone, Copy, PartialEq)]
#[repr(u32)]
pub enum Reading {
    Cpu = 0, Temp = 1, Jitter = 2, Limits = 3, IrqLatency = 4,
    Irq = 5, Status = 6, Net = 7,
}

struct Sample(bool);
impl Drop for Sample {
    fn drop(&mut self) {
        if self.0 { unsafe { lab_sample_cancel() }; }
    }
}

pub fn parse_core(s: &str) -> Command<'static> {
    let mut parts = s.split_ascii_whitespace();
    parts.next();
    let Some(id) = parts.next().filter(|s| s.len() <= 2 && s.bytes().all(|c| c.is_ascii_digit()))
        .and_then(|s| s.parse::<u8>().ok()) else {
        return Command::Core(255, 0);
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

pub async fn answer(cmd: Command<'_>, out: &mut Reply) -> fmt::Result {
    if cmd == Command::Freq(u32::MAX) {
        out.status = 2;
        return out.write_str("Use freq to read the clock. Try freq 50% or freq max on supported CPUs.\r\n");
    }
    if matches!(cmd, Command::Cores | Command::Core(..)) {
        let count = unsafe { lab_cpu_count() };
        let (id, op) = if let Command::Core(id, op) = cmd { (id, op) } else { (0, 0) };
        if id >= count || (id == 0 && op != 0) {
            out.status = 2;
            return out.write_str(if id == 0 { "Core 0 runs the console and cannot take jobs.\r\n" }
                else { "Use cores to list CPUs, or core ID start [xorshift|fir], benchmark, status or stop.\r\n" });
        }
        let ids = if cmd == Command::Cores { 0..count } else { id..id + 1 };
        for k in ids {
            let mut ticket = [0; 2];
            let tail = &mut out.bytes[out.len..];
            let n = poll_fn(|_| match unsafe {
                lab_core_reply(k.into(), op.into(), (cmd == Command::Cores) as i32, &mut ticket, tail.as_mut_ptr(), tail.len() as u32)
            } {
                0 => Poll::Pending,
                n => Poll::Ready(n),
            }).await;
            out.append_report(n);
        }
        return Ok(());
    }
    let mut sample = Sample(false);
    let mut counters = [0; 13];
    let mut state = [0; 4];
    let mut until = 0;
    let n = poll_fn(|_| {
        let dst = out.bytes.as_mut_ptr();
        let cap = out.bytes.len() as u32;
        // A zero result parks the future until the next device or timer
        // turn. Observers own separate buffers and never arm a sample.
        let n = match cmd {
            Command::Read(kind) => unsafe {
                lab_monitor(kind as u32, (!sample.0) as i32, &mut counters, dst, cap)
            },
            Command::Freq(mhz) => unsafe { lab_clock_reply(mhz, &mut state, &mut until, dst, cap) },
            _ => unreachable!(),
        };
        sample.0 = n == 0 && matches!(cmd, Command::Read(_));
        if n == 0 { Poll::Pending } else { Poll::Ready(n) }
    }).await;
    out.append_report(n);
    Ok(())
}
