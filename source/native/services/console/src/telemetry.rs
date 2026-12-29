use super::*;

unsafe extern "C" {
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

pub async fn answer(cmd: Command<'_>, out: &mut Reply) -> fmt::Result {
    if cmd == Command::Freq(u32::MAX) {
        out.status = 2;
        return out.write_str("Use freq to read the clock. Target settings require a supported profile.\r\n");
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
    out.finish_report(n);
    Ok(())
}
