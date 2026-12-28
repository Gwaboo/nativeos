use super::*;

unsafe extern "C" {
    fn lab_telemetry(mode: u32, values: *mut u64, brand: *mut u8) -> i32;
}

fn mhz(n: u64) -> impl fmt::Display {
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
fn ns(ticks: u64, hz: u64) -> u64 {
    // Keep intermediate products bounded even for a long outlier.
    let scale = if hz > 10_000_000_000 { 2 } else { 1 };
    let rounded = (hz + scale / 2) / scale;
    (ticks / rounded) * (1_000_000_000 / scale)
        + ((ticks % rounded) * (1_000_000_000 / scale) + rounded / 2) / rounded
}

pub fn answer(cmd: Command, out: &mut Reply) -> fmt::Result {
    let mode = match cmd {
        Command::Cpu => 0,
        Command::Temp => 1,
        Command::Limits => 3,
        _ => 2,
    };
    let mut values = [0u64; 12];
    let mut brand = [0u8; 48];
    if unsafe { lab_telemetry(mode, values.as_mut_ptr(), brand.as_mut_ptr()) } == 0 {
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
            if v[2] != 0 {
                writeln!(out, "{} cores / {} threads available\r", v[2], v[3])?;
            }
            writeln!(out, "Native uses 1 boot processor | APIC ID {}\r", v[1])?;
            writeln!(
                out,
                "CPUID base {} | max {} | 10 ms active average {}\r",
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
                "Active samples out of 100 over 10 ms | APERF/time ~{} | non-turbo ratio {}x\r",
                mhz(v[10]),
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
        _ => {
            let us = ns(v[1], v[0]) / 1000;
            writeln!(
                out,
                "Boot core | {} intervals in {}.{:03} ms | network polling paused during sample\r",
                v[2],
                us / 1000,
                us % 1000
            )?;
            let mark = |n: u64| if n >= 1024 { ">=" } else { "" };
            writeln!(
                out,
                "Loop gaps incl. timer cost | median {}{} ns | p99 {}{} ns\r",
                mark(v[3]),
                ns(v[3], v[0]),
                mark(v[4]),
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
