use super::*;

unsafe extern "C" {
    fn lab_speed_ack(state: *mut u32, until: *mut u64) -> i32;
    fn lab_sample(mode: u32, values: *mut u64, first: i32) -> i32;
    fn lab_sample_cancel();
    fn lab_frequency(request: u32, state: *mut u32) -> i32;
    fn lab_telemetry(mode: u32, values: *mut u64, brand: *mut u8) -> i32;
}

pub(super) fn mhz(n: u64) -> impl fmt::Display {
    struct Mhz(u64);
    impl fmt::Display for Mhz {
        fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
            if self.0 == 0 {
                f.write_str("unavailable")
            } else {
                write!(f, "{} MHz", self.0)
            }
        }
    }
    Mhz(n)
}

fn sensor(out: &mut Reply, label: &str, raw: u64, target: u64) -> fmt::Result {
    let margin = (raw >> 16) & 127;
    if raw & (1 << 31) == 0 || margin > target {
        return writeln!(out, "{label} unavailable\r");
    }
    writeln!(
        out,
        "{label} {} C | {} C to TjMax | thermal status {}\r",
        target - margin,
        margin,
        if raw & 1 != 0 { "active" } else { "clear" }
    )
}
pub(super) fn ns(ticks: u64, hz: u64) -> u64 {
    // Keep intermediate products bounded even for a long outlier.
    let scale = if hz > 10_000_000_000 { 2 } else { 1 };
    let rounded = (hz + scale / 2) / scale;
    (ticks / rounded) * (1_000_000_000 / scale)
        + ((ticks % rounded) * (1_000_000_000 / scale) + rounded / 2) / rounded
}

// The sole executor polls again after servicing network and device events.
async fn timed(mode: u32, values: &mut [u64; 13]) -> i32 {
    struct Measurement(bool);
    impl Drop for Measurement {
        fn drop(&mut self) {
            if self.0 {
                unsafe { lab_sample_cancel() };
            }
        }
    }
    let mut active = Measurement(false);
    core::future::poll_fn(|_| {
        let n = unsafe { lab_sample(mode, values.as_mut_ptr(), (!active.0) as i32) };
        active.0 = n < 0;
        if n < 0 { core::task::Poll::Pending } else { core::task::Poll::Ready(n) }
    }).await
}

pub async fn frequency(request: u32, out: &mut Reply) -> fmt::Result {
    if request == u32::MAX {
        out.status = 2;
        return out.write_str("Use freq to read the clock. Target settings require a supported profile.\r\n");
    }
    let mut state = [0u32; 4];
    if unsafe { lab_frequency(request, state.as_mut_ptr()) } == 0 {
        if request == 0 {
            let mut stats = [0u32; 16];
            unsafe { lab_stats(stats.as_mut_ptr()) };
            return writeln!(out, "Active clock {} | target unavailable\r", mhz(stats[11] as u64));
        }
        out.status = 1;
        return out.write_str("Frequency control unavailable or readback failed.\r\n");
    }
    if request != 0 && state[2] != 4 {
        let mut until = 0u64;
        let rc = core::future::poll_fn(|_| {
            let n = unsafe { lab_speed_ack(state.as_mut_ptr(), &mut until) };
            if n == 2 { core::task::Poll::Pending } else { core::task::Poll::Ready(n) }
        }).await;
        if rc != 1 {
            out.status = 1;
            return writeln!(out, "Target {} MHz | only {}/4 cores confirmed\r", state[0], state[2]);
        }
    }
    let mut v = [0u64; 12];
    let mut brand = [0u8; 48];
    unsafe { lab_telemetry(0, v.as_mut_ptr(), brand.as_mut_ptr()) };
    writeln!(out, "Target {} MHz | latest desktop sample {}\r", state[0], mhz(v[8]))?;
    writeln!(out, "Shared target confirmed on {}/4 cores\r", state[2])?;
    if state[3] != 0 {
        let [high, _, efficient, low] = state[3].to_le_bytes();
        writeln!(
            out,
            "Speed Shift | low {low} | efficient {efficient} | high {high}\r"
        )?;
    } else {
        writeln!(out, "SpeedStep | Turbo chooses the effective clock\r")?;
    }
    let [a, b, c, d] = state[1].to_le_bytes();
    writeln!(
        out,
        "Turbo ratios for 1/2/3/4 active cores: {a}x / {b}x / {c}x / {d}x\r"
    )
}

pub async fn answer(cmd: Command<'_>, out: &mut Reply) -> fmt::Result {
    let mode = match cmd {
        Command::Cpu => 0,
        Command::Temp => 1,
        Command::Limits => 3,
        Command::IrqLatency => 4,
        _ => 2,
    };
    let mut values = [0u64; 13];
    let mut brand = [0u8; 48];
    let samples = if mode >= 2 {
        timed(mode, &mut values).await
    } else {
        unsafe { lab_telemetry(mode, values.as_mut_ptr(), brand.as_mut_ptr()) }
    };
    if samples == 0 {
        out.status = 1;
        return out.write_str("Measurement unavailable on this CPU.\r\n");
    }
    let v = values;
    match cmd {
        Command::Cpu => {
            let name = core::str::from_utf8(&brand)
                .unwrap_or("")
                .trim_matches(['\0', ' ']);
            writeln!(
                out,
                "{} | CPUID {:08x}\r",
                if name.is_empty() { "x86-64" } else { name },
                v[0]
            )?;
            let state = match v[9] {
                1 => "already enabled",
                2 => "enabled at boot, verified",
                3 => "verification failed",
                _ => "setup skipped",
            };
            writeln!(
                out,
                "Turbo Boost {} | {}\r",
                if v[10] != 0 {
                    "enabled"
                } else {
                    "disabled or unavailable"
                },
                state
            )?;
            match v[11] & 255 {
                1 => writeln!(out, "Hardware-managed P-states active\r")?,
                2 => writeln!(out, "SpeedStep inactive\r")?,
                3 => writeln!(
                    out,
                    "Turbo ratio {}x | request skipped\r",
                    (v[11] >> 8) & 255
                )?,
                4 => writeln!(
                    out,
                    "SpeedStep at boot {}x | requested 31x | readback {}x ({})\r",
                    (v[11] >> 8) & 255,
                    (v[11] >> 16) & 255,
                    if v[11] >> 24 == 1 {
                        "verified"
                    } else {
                        "mismatch"
                    }
                )?,
                _ => (),
            }
            if v[2] != 0 {
                writeln!(out, "{} cores / {} threads available\r", v[2], v[3])?;
            }
            writeln!(out, "Console on boot processor | APIC ID {}\r", v[1])?;
            writeln!(
                out,
                "CPUID base {} | max {} | Desktop active average {}\r",
                mhz(v[4]),
                mhz(v[5]),
                mhz(v[8])
            )?;
            writeln!(
                out,
                "TSC ~{} Hz | invariant {}\r",
                v[6],
                if v[7] != 0 { "yes" } else { "unreported" }
            )
        }
        Command::Limits => {
            writeln!(
                out,
                "Live limits | {samples}/100 samples over {} us | desktop active average {} | non-turbo ratio {}x\r",
                v[12], mhz(v[10]),
                v[11]
            )?;
            writeln!(out,"External PROCHOT limit {} | external PROCHOT/FORCEPR input {} | CPU thermal limit {}\r",v[0],v[1],v[2])?;
            writeln!(
                out,
                "PL1 {} | PL2 {} | VR thermal {} | VR current {}\r",
                v[3], v[4], v[5], v[6]
            )?;
            writeln!(
                out,
                "Live reasons OR 0x{:04x} | sticky log 0x{:04x} | core status 0x{:04x}\r",
                v[7], v[8], v[9]
            )
        }
        Command::Temp => {
            writeln!(out, "TjMax {} C\r", v[0])?;
            sensor(out, "Boot core", v[1], v[0])?;
            sensor(out, "Package", v[2], v[0])
        }
        Command::IrqLatency => {
            if v[2] == 0 {
                return out.write_str("No timer IRQs observed during active wait.\r\n");
            }
            writeln!(
                out,
                "Core 0 | timer IRQ to foreground while awake | {} samples in {} us\r",
                v[2], v[12]
            )?;
            writeln!(
                out,
                "Median {} ticks ({} ns) | p99 {} ticks ({} ns) | max {} ticks ({} ns)\r",
                v[3], ns(v[3], v[0]), v[4], ns(v[4], v[0]), v[5], ns(v[5], v[0])
            )?;
            if v[9] != 0 {
                writeln!(out, "SMIs during sample {}\r", v[10])?;
            }
            Ok(())
        }
        _ => {
            let us = ns(v[1], v[0]) / 1000;
            writeln!(
                out,
                "Boot core | {} live timer samples in {}.{:03} ms | {} missed periods\r",
                v[2],
                us / 1000,
                us % 1000, v[11]
            )?;
            writeln!(
                out,
                "Deadline lateness at 100 us cadence | median {} ns | p99 {} ns\r",
                ns(v[3], v[0]),
                ns(v[4], v[0])
            )?;
            writeln!(
                out,
                "Max {} ns ({} TSC ticks) | >=1 us {} | >=10 us {} | >=100 us {}\r",
                ns(v[5], v[0]),
                v[5],
                v[6],
                v[7],
                v[8]
            )?;
            if v[9] == 0 {
                out.write_str("SMI counter unavailable\r\n")
            } else {
                writeln!(out, "SMIs during sample {}\r", v[10])
            }
        }
    }
}
