#![no_std]
macro_rules! native_version {
    () => { concat!(env!("CARGO_PKG_VERSION_MINOR"), ".", env!("CARGO_PKG_VERSION_PATCH")) };
}
mod boot;
mod cores;
mod files;
mod offload;
mod store;
mod web;
use offload::offload;
mod telemetry;
mod wifi;

/// Hash before the timer engine and device dispatcher start.
///
/// # Safety
/// Caller provides an immutable EFI image and a separate 32-byte output buffer.
#[no_mangle]
pub unsafe extern "C" fn boot_image_sha256(data: *const u8, size: usize, out: *mut [u8; 32]) {
    use sha2::{Digest, Sha256};
    let image = unsafe { core::slice::from_raw_parts(data, size) };
    unsafe { *out = Sha256::digest(image).into() };
}

// The driver retains the private, immutable image until this call returns.
// Yield between groups of four SHA-256 blocks, even on CPUs without SHA-NI.
#[no_mangle]
pub unsafe extern "C" fn firmware_sha256(data: *const u8, size: usize, expected: *const u8) -> i32 {
    use sha2::{Digest, Sha256};
    let mut image = unsafe { core::slice::from_raw_parts(data, size) };
    let digest = unsafe { core::slice::from_raw_parts(expected, 32) };
    let mut hash = Sha256::new();
    while image.len() > 256 {
        hash.update(&image[..256]);
        image = &image[256..];
        unsafe { device_turn() };
    }
    hash.update(image);
    (hash.finalize().as_slice() == digest) as i32
}

// The C poller retains ownership of Ethernet,
// link changes, DHCP, ARP and ICMP. SSH authenticates the client key.
use core::{
    cell::RefCell,
    fmt::{self, Write as _},
    future::{poll_fn, Future},
    task::{Context, Poll, Waker},
};
use embedded_io_async::{ErrorKind, ErrorType, Read, Write};
use rand_chacha::ChaCha20Rng;
use rand_core::{Rng, SeedableRng};
use smoltcp::{
    iface::{Config, Interface, SocketHandle, SocketSet, SocketStorage},
    phy::{self, Device, Medium},
    socket::tcp,
    time::{Duration, Instant},
    wire::{HardwareAddress, IpCidr, Ipv4Address},
};
use zssh::{
    ed25519_dalek::{SigningKey, VerifyingKey},
    AuthMethod, Behavior, PublicKey, Request, SecretKey, Transport, TransportError,
};

unsafe extern "C" {
    fn device_turn();
    fn volume_space(index: u32, total: *mut u64, available: *mut u64) -> i32;
    fn lab_time() -> u64;
    // -1 means the lease or link ended. Each poll consumes at most one packet.
    fn lab_wait(tcp_us: u64);
    fn lab_wifi_select(name:*const u8,size:usize)->i32;
    fn lab_board_cancel(code: u32);
    fn lab_board(code: u32, dst: *mut u8, cap: u32) -> i32;
    fn lab_irqs(data: *mut u64) -> u32;
    fn lab_listen();
    fn lab_service(resume: i32) -> i32;
    fn lab_transport(step: Option<unsafe extern "C" fn(*mut ()) -> u64>, arg: *mut ());
    fn lab_read(dst: *mut *const u8) -> i32;
    fn lab_release();
    fn lab_tx() -> *mut u8;
    fn lab_send(n: usize);
    fn lab_storage(dst: *mut u32) -> u32;
    fn lab_stats(dst: *mut u32);
    fn lab_display(event: u32);
    fn lab_poweroff();
    fn lab_reboot();
    fn lab_can_reboot() -> i32;
    fn lab_fault() -> !;
}
#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! {
    unsafe { lab_fault() }
}
fn now() -> Instant {
    Instant::from_millis(unsafe { lab_time() } as i64)
}
fn display(n: u32) {
    unsafe { lab_display(n) }
}
struct Link<'a>(Option<&'a [u8]>);
struct Rx<'a>(&'a [u8]);
struct Tx<'a>(&'a mut [u8]);
impl Link<'_> {
    fn tx(&mut self) -> Option<Tx<'_>> {
        // Only this foreground Device can reserve a free TX slot. The
        // exclusive borrow keeps it unique until consume or token drop.
        let p = unsafe { lab_tx() };
        if p.is_null() {
            return None;
        }
        Some(Tx(unsafe { core::slice::from_raw_parts_mut(p, 1500) }))
    }
}
impl phy::RxToken for Rx<'_> {
    fn consume<R, F: FnOnce(&[u8]) -> R>(self, f: F) -> R {
        f(self.0)
    }
}
impl phy::TxToken for Tx<'_> {
    fn consume<R, F: FnOnce(&mut [u8]) -> R>(self, n: usize, f: F) -> R {
        let data = &mut self.0[..n];
        data.fill(0);
        let r = f(data);
        // The device owns the buffer after this call. No further accesses.
        unsafe { lab_send(n) }
        r
    }
}
impl<'b> Device for Link<'b> {
    type RxToken<'a>
        = Rx<'a>
    where
        Self: 'a;
    type TxToken<'a>
        = Tx<'a>
    where
        Self: 'a;
    fn receive(&mut self, _: Instant) -> Option<(Rx<'_>, Tx<'_>)> {
        let packet = self.0.take()?;
        Some((Rx(packet), self.tx()?))
    }
    fn transmit(&mut self, _: Instant) -> Option<Tx<'_>> {
        self.tx()
    }
    fn capabilities(&self) -> phy::DeviceCapabilities {
        let mut c = phy::DeviceCapabilities::default();
        c.medium = Medium::Ip;
        c.max_transmission_unit = 1500;
        c
    }
}

struct Stream<'a, 'b> {
    set: &'a RefCell<SocketSet<'b>>,
    handle: SocketHandle,
}
impl ErrorType for Stream<'_, '_> {
    type Error = ErrorKind;
}
impl Read for Stream<'_, '_> {
    async fn read(&mut self, b: &mut [u8]) -> Result<usize, ErrorKind> {
        poll_fn(|_| {
            let mut set = self.set.borrow_mut();
            let sock = set.get_mut::<tcp::Socket>(self.handle);
            if b.is_empty() {
                return Poll::Ready(Ok(0));
            }
            if sock.can_recv() {
                return Poll::Ready(sock.recv_slice(b).map_err(|_| ErrorKind::ConnectionAborted));
            }
            if !sock.may_recv() {
                return Poll::Ready(Ok(0));
            }
            Poll::Pending
        })
        .await
    }
}
impl Write for Stream<'_, '_> {
    async fn write(&mut self, b: &[u8]) -> Result<usize, ErrorKind> {
        poll_fn(|_| {
            let mut set = self.set.borrow_mut();
            let sock = set.get_mut::<tcp::Socket>(self.handle);
            if !sock.may_send() {
                return Poll::Ready(Err(ErrorKind::ConnectionAborted));
            }
            if sock.can_send() || b.is_empty() {
                return Poll::Ready(sock.send_slice(b).map_err(|_| ErrorKind::ConnectionAborted));
            }
            Poll::Pending
        })
        .await
    }
    async fn flush(&mut self) -> Result<(), ErrorKind> {
        Ok(())
    }
}

#[derive(Clone, Copy, PartialEq)]
enum Command {
    WifiJoin,
    SelectWifi([u8;32],usize),
    Board(u32),
    Store(u8, u8),
    Cpu,
    Freq(u32),
    Core(u8, u8),
    Temp,
    Limits,
    Jitter,
    IrqLatency,
    Irq,
    Status,
    Net,
    Nvme,
    Fs,
    Identify,
    Clear,
    Help,
    Exit,
    NoReset,
    PowerOff,
    Reboot,
    Boot([u8; 512], usize),
    Files([u8; 512], usize),
    Unknown,
}
fn parse(s: &str) -> Command {
    match s.trim() {
        t if t == "store" || t.starts_with("store ") => store::parse(t),
        "reboot" if unsafe { lab_can_reboot() } == 0 => Command::NoReset,
        "poweroff" => Command::PowerOff,
        "reboot" => Command::Reboot,
        t if t.len() <= 512
            && matches!(t.split(' ').next(), Some("ls" | "cat" | "write" | "save")) =>
        {
            let mut bytes = [0; 512];
            bytes[..t.len()].copy_from_slice(t.as_bytes());
            Command::Files(bytes, t.len())
        }
        t if t == "boot" || t.starts_with("boot ") => {
            if t.len() > 512 {
                return Command::Unknown;
            }
            let mut b = [0; 512];
            b[..t.len()].copy_from_slice(t.as_bytes());
            Command::Boot(b, t.len())
        }
        "cores" => Command::Core(4, 0),
        t if t == "core" || t.starts_with("core ") => cores::parse(t),
        "freq" => Command::Freq(0),
        "freq max" => Command::Freq(3100),
        t if t.starts_with("freq ") => {
            let raw = t[5..].trim();
            let n = raw.parse::<u32>().unwrap_or(0);
            let ok = raw.bytes().all(|c| c.is_ascii_digit())
                && (800..=3100).contains(&n)
                && n % 100 == 0;
            Command::Freq(if ok { n } else { u32::MAX })
        }
        "cpu" => Command::Cpu,
        "limits" => Command::Limits,
        "temp" => Command::Temp,
        "audio" => Command::Board(43),
        "audio pins" => Command::Board(49),
        "audio test" => Command::Board(47),
        "desktop sound" => Command::Board(48),
        "desktop wifi" => Command::Board(51),
        t if t.starts_with("wifi select ") && (13..=44).contains(&t.len()) => {
            let mut name = [0;32];
            name[..t.len()-12].copy_from_slice(&t.as_bytes()[12..]);
            Command::SelectWifi(name,t.len()-12)
        }
        "wifi" => Command::Board(44),
        "wifi join" => Command::WifiJoin,
        "wifi verify" => Command::Board(45),
        "wifi init" => Command::Board(46),
        "wifi scan" => Command::Board(50),
        "pci" => Command::Board(1),
        "pci bars" => Command::Board(2),
        "mem" => Command::Board(3),
        "mem test" => Command::Board(4),
        "mem latency" => Command::Board(36),
        "mem copy" => Command::Board(37),
        "simd" => Command::Board(38),
        "io test" => Command::Board(52),
        "driver check" => Command::Board(68),
        "dma" => Command::Board(55),
        t if t.starts_with("dma ") => {
            let Some((name, core)) = t.rsplit_once(' ') else { return Command::Unknown };
            let base = match name {
                "dma reads" => 56,
                "dma desktop" => 60,
                "dma remote" => 64,
                _ => return Command::Unknown,
            };
            match core.as_bytes() {
                [n @ b'0'..=b'3'] => Command::Board(base + u32::from(*n - b'0')),
                _ => Command::Unknown,
            }
        }
        "rtc" => Command::Board(5),
        "sensors" => Command::Board(7),
        "watchdog" => Command::Board(8),
        "sata" => Command::Board(9),
        "usb" => Command::Board(10),
        "usb start" => Command::Board(11),
        t if t.starts_with("eject ") || t.starts_with("check ") => {
            let (op, mount) = t.split_once(' ').unwrap();
            let index = match mount.as_bytes() {
                b"/usb" => 0,
                [b'/', b'u', b's', b'b', n @ b'2'..=b'8'] => u32::from(*n - b'1'),
                _ => return Command::Unknown,
            };
            let base = if op == "eject" { 12 } else { 20 };
            Command::Board(base + index)
        }
        "desktop" => Command::Board(30),
        "gpu" => Command::Board(53),
        "desktop display" => Command::Board(54),
        "desktop devices" => Command::Board(42),
        "desktop notepad" => Command::Board(41),
        "desktop computer" => Command::Board(40),
        "desktop files" => Command::Board(31),
        "desktop console" => Command::Board(32),
        "desktop monitor" => Command::Board(33),
        "desktop settings" => Command::Board(34),
        "desktop about" => Command::Board(39),
        "desktop show" => Command::Board(35),
        "board" => Command::Board(6),
        "irq" | "clocks" => Command::Irq,
        "jitter" => Command::Jitter,
        "irq latency" => Command::IrqLatency,
        "status" => Command::Status,
        "net" => Command::Net,
        "nvme" => Command::Nvme,
        "fs" => Command::Fs,
        "identify" => Command::Identify,
        "clear" => Command::Clear,
        "help" => Command::Help,
        "exit" | "quit" => Command::Exit,
        _ => Command::Unknown,
    }
}
struct Session<'a, 'b> {
    stream: Stream<'a, 'b>,
    rng: ChaCha20Rng,
    host: SecretKey,
    client: VerifyingKey,
}
impl<'a, 'b> Behavior for Session<'a, 'b> {
    type Stream = Stream<'a, 'b>;
    fn stream(&mut self) -> &mut Self::Stream {
        &mut self.stream
    }
    type Random = ChaCha20Rng;
    fn random(&mut self) -> &mut Self::Random {
        &mut self.rng
    }
    fn host_secret_key(&self) -> &SecretKey {
        &self.host
    }
    type User = ();
    fn allow_user(&mut self, user: &str, method: &AuthMethod) -> Option<()> {
        match method {
            AuthMethod::PublicKey(PublicKey::Ed25519 { public_key })
                if user == "lab" && public_key == &self.client =>
            {
                Some(())
            }
            _ => None,
        }
    }
    fn allow_shell(&self) -> bool {
        true
    }
    type Command = Command;
    fn parse_command(&mut self, c: &str) -> Command {
        parse(c)
    }
}

struct Reply {
    bytes: [u8; 8192],
    status: u32,
    len: usize,
}
impl fmt::Write for Reply {
    fn write_str(&mut self, s: &str) -> fmt::Result {
        let end = self.len + s.len();
        self.bytes
            .get_mut(self.len..end)
            .ok_or(fmt::Error)?
            .copy_from_slice(s.as_bytes());
        self.len = end;
        Ok(())
    }
}
fn storage_reply(out: &mut Reply, cmd: Command) -> fmt::Result {
    // Boot profile from drivers/nvme/storage.h. Both disk types use stage 20.
    const REFERENCE: u32 = 0;
    const AHCI: u32 = 2;
    const LIVE: u32 = 3;
    let mut a = [0u32; 16];
    let profile = unsafe { lab_storage(a.as_mut_ptr()) };
    let phase = a[0] as usize;
    if cmd == Command::Nvme {
        match profile {
            AHCI => return out.write_str("Boot storage uses SATA (AHCI). See sata.\r\n"),
            LIVE => return out.write_str("Live workspace runs in RAM.\r\n"),
            _ => (),
        }
    }
    if cmd == Command::Fs {
        for (i, label) in ["Workspace", "EFI"].iter().enumerate() {
            let (mut total, mut free) = (0u64, 0u64);
            if unsafe { volume_space(i as u32, &mut total, &mut free) } != 0 {
                writeln!(out, "{label} | {free} bytes free / {total} bytes usable\r")?;
            }
        }
        let access = if files::ready() { "read/write" } else { "offline" };
        if profile == LIVE {
            return writeln!(out, "Live RAM | /workspace | {access}\r");
        }
        let disk = if profile == AHCI { "SATA (AHCI)" } else { "NVMe" };
        writeln!(out, "{disk} | /workspace | {access}\r")?;
    }
    let names = [
        "not probed",
        "PCI path",
        "storage device path",
        "PCI class or BAR",
        "DMA allocation",
        "boot device identity",
        "PCI resource",
        "capabilities",
        "controller disable",
        "controller enable",
        "controller identify",
        "namespace identify",
        "completion queue",
        "submission queue",
        "GPT",
        "FAT32 BPB",
        "lab directory",
        "Menu.efi",
        "Native.efi",
        "Motion.bin",
        "OK",
    ];
    if phase != 20 {
        writeln!(
            out,
            "Boot check stopped at {} (stage {}, code {:x})\r",
            if profile == AHCI && (7..=13).contains(&phase) {
                "SATA initialization"
            } else {
                names.get(phase).copied().unwrap_or("unknown")
            },
            phase,
            a[1]
        )?;
    }
    if cmd == Command::Nvme {
        if phase < 6 {
            return Ok(());
        }
        let bytes = (a[5] as u64 | ((a[6] as u64) << 32)) * a[4] as u64;
        write!(
            out,
            "NVMe {:04x}:{:04x} | PCI {:02x}:{:02x}.{} | NS {}\r\n",
            a[2] & 65535,
            a[2] >> 16,
            (a[15] >> 16) & 255,
            (a[15] >> 11) & 31,
            (a[15] >> 8) & 7,
            a[3]
        )?;
        if phase >= 12 {
            write!(
                out,
                "{} bytes | {} B sectors | {} reads at boot\r\n",
                bytes, a[4], a[7]
            )?;
        }
    } else if phase == 20 {
        let mib = (a[9] as u64 * a[4] as u64) >> 20;
        if profile != REFERENCE {
            return writeln!(out, "GPT #{} | FAT32 {mib} MiB\r", a[8]);
        }
        write!(
            out,
            "GPT #{} | FAT32 {mib} MiB | {} B clusters | read-only boot check\r\n",
            a[8], a[4] * a[10]
        )?;
        write!(
            out,
            "Menu.efi   {} bytes\r\nNative.efi {} bytes CRC32 {:08x}\r\nMotion.bin {} bytes\r\n",
            a[11], a[12], a[14], a[13]
        )?;
    }
    Ok(())
}

fn interrupt_report(out: &mut Reply) -> fmt::Result {
    let mut a = [0u64; 19];
    let late_timer = match unsafe { lab_irqs(a.as_mut_ptr()) } {
        0 => "none",
        1 => "load chart",
        2 => "status refresh",
        3 => "I/O test",
        _ => "other",
    };
    let mode = match a[0] {
        2 => "TSC deadline",
        1 => "APIC countdown",
        _ => "unavailable",
    };
    writeln!(out, "TSC {} Hz | one-shot timers {mode}\r", a[1])?;
    writeln!(
        out,
        "Timer IRQs | core 0 {} | core 1 {} | core 2 {} | core 3 {}\r",
        a[2], a[3], a[4], a[5]
    )?;
    writeln!(
        out,
        "RTL8168H {} | network IRQs {} | other {} | setup {}/4\r",
        if a[8] == 4 { "MSI" } else { "polling" },
        a[6],
        a[7],
        a[8]
    )?;
    writeln!(out, "xHCI USB IRQs {} | worker reply IRQs {}\r", a[12], a[18])?;
    if a[1] != 0 {
        writeln!(
            out,
            "Timer callbacks {} | late last {} ticks ({} ns) | max {} ticks ({} ns) | max callback {late_timer}\r",
            a[15], a[16], telemetry::ns(a[16], a[1]), a[17], telemetry::ns(a[17], a[1])
        )?;
    }
    writeln!(
        out,
        "Core 0 foreground IRQs {} | device and worker interrupts while active {}\r",
        if a[13] != 0 { "enabled" } else { "disabled" },
        a[14]
    )?;
    writeln!(
        out,
        "Core 0 always awake | IRQ waits {} | idle {} ms | fallback waits {}\r",
        a[9], a[10], a[11]
    )
}

// Arm cleanup before the first submission. On cancellation the inner
// offload drains the pinned reply before this guard releases the audit
// or measurement, even on disconnect during its first batch.
async fn board_reply(code: u32, out: &mut Reply, runnable: &core::cell::Cell<bool>) {
    struct Pending(u32);
    impl Drop for Pending {
        fn drop(&mut self) {
            if self.0 != 0 {
                unsafe { lab_board_cancel(self.0) };
            }
        }
    }
    let batched = matches!(code, 20..=27 | 52);
    let mut pending = Pending(if batched {code} else {0});
    let n = loop {
        let n = unsafe { offload(|| lab_board(code, out.bytes.as_mut_ptr(), out.bytes.len() as u32)) }.await;
        if n != 0 || !batched {
            pending.0 = 0;
            break n;
        }
        poll_fn(|_| {
            if runnable.replace(!runnable.get()) { Poll::Ready(()) } else { Poll::Pending }
        }).await;
    };
    out.len = (n.unsigned_abs() as usize).min(out.bytes.len());
    out.status = (n < 0) as _;
}

fn stats_reply(cmd: Command, out: &mut Reply) -> fmt::Result {
    let mut s = [0u32; 16];
    unsafe { lab_stats(s.as_mut_ptr()) };
    let ip = Ipv4Address::from(s[0].to_be_bytes());
    if cmd == Command::Status {
        write!(out,"NativeOS {} | UEFI boot services exited\r\nConsole on boot processor | initial APIC ID {} | uptime {} s\r\nFramebuffer {}x{} | Ethernet {}\r\nDesktop | core 0 active clock {}\r\n",native_version!(),s[1],unsafe{lab_time()}/1000,s[2],s[3],ip,telemetry::mhz(s[11] as u64))
    } else {
        write!(out,"RTL8168H | {} Mbps | DHCP {} | ACKs {}\r\nRX {} | TX {} | Bad {} | Overrun {} | Ping replies {}\r\nDMA {} | RX/TX swaps {} | lines flushed {} | TX busy {}\r\n",s[4],ip,s[5],s[6],s[7],s[8],s[9],s[10],if s[12]!=0{"coherent"}else{"explicit sync"},s[13],s[14],s[15])
    }
}

async fn answer(cmd: Command, runnable: &core::cell::Cell<bool>) -> Reply {
    let mut out = Reply {
        bytes: [0; 8192],
        status: 0,
        len: 0,
    };
    let _=match cmd{
  Command::Nvme|Command::Fs=>storage_reply(&mut out,cmd),
  Command::WifiJoin=>out.write_str("Use the encrypted provisioning channel.\r\n"),
  Command::SelectWifi(name,n)=>{
    if unsafe { offload(|| lab_wifi_select(name.as_ptr(),n)) }.await!=0 {out.write_str("Checking selected WPA2 network. Use wifi for status.\r\n")}
    else {out.status=1;out.write_str("Radio busy or unavailable.\r\n")}
  },
  Command::Board(code)=>{board_reply(code,&mut out,runnable).await;Ok(())},
  Command::Store(index,op)=>store::answer(index,op,&mut out).await,
  Command::Irq=>interrupt_report(&mut out),
  Command::Core(id,op)=>cores::answer(id,op,&mut out).await,
  Command::Freq(mhz)=>telemetry::frequency(mhz,&mut out).await,
  Command::Cpu|Command::Temp|Command::Limits|Command::Jitter|Command::IrqLatency=>telemetry::answer(cmd,&mut out).await,
  Command::Status|Command::Net=>stats_reply(cmd,&mut out),
  Command::Identify=>{display(2);out.write_str("Identification banner on the local display.\r\n")},
  Command::Clear=>{display(3);out.write_str("Identification banner cleared.\r\n")},
  Command::Help=>out.write_str("store    list | refresh | install/update/remove NAME   See store list for names\r\ngpu      Connected monitors and hardware scanout\r\ndesktop  Display state or display, files, computer, notepad, console, monitor, settings, sound, wifi, about, show\r\naudio    Devices and DMA status, audio test plays a short ping\r\nwifi     Radio status, wifi verify, wifi init, wifi scan (passive)\r\nboard    Hardware and drivers\r\ndriver check    Test bundled read-only PCI drivers\r\nio test  One second of paired read-only NVMe and USB checks\r\nsensors  CPU, PCH and power\r\nwatchdog Report watchdog state\r\nsata     AHCI link status\r\nusb      Hot-plug, devices and USB interrupts\r\ncheck /usb[N]    Read-only exFAT allocation check\r\neject /usb[N]    Flush and unmount a USB drive\r\npci      Devices or pci bars\r\nmem      Page pool or mem test\r\nsimd     Per-core vector checks and FIR timing\r\nmem copy       Warm RAM copy comparison\r\nmem latency    Dependent reads, 16 KiB to 32 MiB (cooperative batches)\r\nrtc      Boot clock plus elapsed time\r\nstatus   System and uptime\r\ncpu      Model, topology and frequency\r\ncores    Core jobs and load\r\ncore N   start [xorshift|fir], status, benchmark or stop (N = 1..3)\r\nfreq [MHz|max]    Active clock and target where supported\r\ntemp     Thermal sensors and headroom\r\nlimits   External PROCHOT, power and thermal limits\r\nirq      Local timers, Ethernet interrupts and idle time\r\nirq latency    Timer IRQ to foreground while awake, 100 ms\r\njitter   100 ms live timer lateness and SMI count\r\nboot     UEFI boot settings, read/write/verify\r\nnet      Ethernet counters\r\nnvme     NVMe boot device\r\ndma      NVMe queues | dma reads N (both), desktop N or remote N (0..3)\r\nfs       Workspace and read-only boot check\r\nls [dir] List files\r\ncat file Text preview\r\nwrite file text   Save or replace text (alias save)\r\nreboot   Restart the computer\r\npoweroff Shut down\r\nidentify Show a banner on the local display\r\nclear    Remove the banner\r\nexit     Close console\r\n"),
  Command::Boot(b,n)=>unsafe { offload(|| boot::answer(&b[..n],&mut out)) }.await,
  Command::Files(b,n)=>{if !files::cli(&b[..n],&mut out,runnable).await{out.status=1;}Ok(())},
  Command::NoReset=>{out.status=1;out.write_str("ACPI reset unavailable.\r\n")},
  Command::PowerOff=>out.write_str("Powering off.\r\n"),
  Command::Reboot=>out.write_str("Restarting NativeOS.\r\n"),
  Command::Unknown=>out.write_str("Unknown command. Type help.\r\n"),
  Command::Exit=>out.write_str("Goodbye.\r\n")
 };
    out
}

async fn serve<'a, 'b>(
    slot: &Slot,
    peer: &Slot,
    reboot: &core::cell::Cell<Option<Command>>,
    session: Session<'a, 'b>,
) -> Result<(), TransportError<Session<'a, 'b>>> {
    let mut packet = [0u8; 35000];
    let mut server = Transport::new(&mut packet, session);
    let mut channel = server.accept().await?;
    // Only an authenticated channel can claim the device and file APIs.
    // Keep this role until close, even if the other session disconnects.
    let observer = peer.role.get() == Role::Primary;
    slot.role.set(if observer { Role::Observer } else { Role::Primary });
    if peer.role.get() == Role::Idle {
        display(1);
    }
    let runnable = &slot.runnable;
    match channel.request() {
        Request::Sftp if observer => {
            channel.write_all_stderr(READ_ONLY).await?;
            channel.exit(1).await
        }
        Request::Sftp => files::run(channel, runnable).await,
        Request::Exec(Command::WifiJoin) if !observer => {
            // Binary stdin only. Never put credentials in shell text or argv.
            let mut b = zeroize::Zeroizing::new([0u8;65]);
            let ok = channel.read_exact_stdin(&mut *b).await? == b.len()
                && unsafe { offload(|| wifi::join(&b)) }.await;
            drop(b);
            channel.exit(if ok {0} else {1}).await
        }
        Request::Exec(cmd) => {
            if observer && !observable(cmd) {
                channel.write_all_stderr(READ_ONLY).await?;
                return channel.exit(1).await;
            }
            if matches!(cmd,Command::Reboot|Command::PowerOff){reboot.set(Some(cmd));}
            let reply = answer(cmd, runnable).await;
            channel.write_all_stdout(&reply.bytes[..reply.len]).await?;
            channel
                .exit(if cmd == Command::Unknown {
                    127
                } else {
                    reply.status
                })
                .await
        }
        Request::Shell => {
            if observer {
                channel.write_all_stdout(READ_ONLY).await?;
            }
            channel
                .write_all_stdout(concat!("NativeOS ", native_version!(), " | type help\r\nlab> ").as_bytes())
                .await?;
            let mut input = [0u8; 512];
            let mut used = 0;
            let mut overflow = false;
            loop {
                // Return the complete credit to the transport before writing replies.
                let mut buf = [0u8; 1];
                if channel.read_exact_stdin(&mut buf).await? == 0 {
                    break;
                }
                for &b in &buf {
                    match b {
                        b'\n' | b'\r' => {
                            if used == 0 && !overflow {
                                continue;
                            }
                            let cmd = if overflow {
                                Command::Unknown
                            } else {
                                parse(core::str::from_utf8(&input[..used]).unwrap_or(""))
                            };
                            if observer && !observable(cmd) {
                                channel.write_all_stdout(READ_ONLY).await?;
                                channel.write_all_stdout(b"lab> ").await?;
                                used = 0;
                                overflow = false;
                                continue;
                            }
                            let reply = answer(cmd, runnable).await;
                            channel.write_all_stdout(&reply.bytes[..reply.len]).await?;
                            if matches!(cmd,Command::Reboot|Command::PowerOff) {
                                reboot.set(Some(cmd));
                            }
                            if cmd == Command::Exit || reboot.get().is_some() {
                                return channel.exit(0).await;
                            }
                            used = 0;
                            overflow = false;
                            channel.write_all_stdout(b"lab> ").await?;
                        }
                        8 | 127 => used = used.saturating_sub(1),
                        32..=126 if used < input.len() => {
                            input[used] = b;
                            used += 1;
                        }
                        _ => overflow = true,
                    }
                }
            }
            channel.exit(0).await
        }
    }
}

const READ_ONLY: &[u8] = b"Primary console busy. Read only: status, net, irq, help, exit.\r\n";
fn observable(cmd: Command) -> bool {
    matches!(cmd, Command::Status | Command::Net | Command::Irq | Command::Help | Command::Exit)
}

#[derive(Clone, Copy, Default, PartialEq)]
enum Role {
    #[default]
    Idle,
    Primary,
    Observer,
}
struct Slot {
    handle: SocketHandle,
    role: core::cell::Cell<Role>,
    runnable: core::cell::Cell<bool>,
}

unsafe extern "C" {
    fn lab_keep_path(ip: u32, port: u16);
    fn lab_async_busy() -> i32;
}
impl Slot {
    fn add<'a>(sockets: &mut SocketSet<'a>, buf: &'a mut [u8; 32768]) -> Self {
        let (rx, tx) = buf.split_at_mut(16384);
        let mut socket = tcp::Socket::new(tcp::SocketBuffer::new(rx), tcp::SocketBuffer::new(tx));
        socket.set_timeout(Some(Duration::from_secs(300)));
        socket.set_nagle_enabled(false);
        socket.set_ack_delay(None);
        Self {
            handle: sockets.add(socket),
            role: Default::default(),
            runnable: Default::default(),
        }
    }

    fn release(&self, peer: &Slot) {
        if self.role.replace(Role::Idle) != Role::Idle && peer.role.get() == Role::Idle {
            display(0);
        }
    }

    async fn listen(
        &self,
        peer: &Slot,
        set: &RefCell<SocketSet<'_>>,
        address: Ipv4Address,
        keys: &[u8; 64],
        client: VerifyingKey,
        mut rng: ChaCha20Rng,
    ) {
        loop {
            // Reset only this socket. Its peer may still be sending, closing
            // or waiting for the final ACK of its handshake.
            {
                let mut sockets = set.borrow_mut();
                let other = sockets.get::<tcp::Socket>(peer.handle).remote_endpoint();
                let (ip, port) = other.map(|ep| {
                    let smoltcp::wire::IpAddress::Ipv4(ip) = ep.addr;
                    (u32::from(ip), ep.port)
                }).unwrap_or_default();
                unsafe { lab_keep_path(ip, port) };
                let tcp = sockets.get_mut::<tcp::Socket>(self.handle);
                tcp.abort();
                if tcp.listen((address, 2222)).is_err() {
                    return;
                }
            }
            let mut syn = None;
            let connected = poll_fn(|_| {
                let sockets = set.borrow();
                let tcp = sockets.get::<tcp::Socket>(self.handle);
                match tcp.state() {
                    tcp::State::Listen if syn.is_none() => Poll::Pending,
                    tcp::State::SynReceived => {
                        let first = syn.get_or_insert_with(now);
                        if now() - *first > Duration::from_secs(8) {
                            Poll::Ready(false)
                        } else {
                            Poll::Pending
                        }
                    }
                    state => Poll::Ready(state == tcp::State::Established),
                }
            }).await;
            if !connected {
                continue;
            }
            let reboot = core::cell::Cell::new(None);
            {
                let session = Session {
                    stream: Stream { set, handle: self.handle },
                    rng: ChaCha20Rng::from_rng(&mut rng),
                    host: SecretKey::Ed25519 {
                        secret_key: SigningKey::from_bytes(keys[..32].try_into().unwrap()),
                    },
                    client,
                };
                let mut fut = core::pin::pin!(serve(self, peer, &reboot, session));
                let started = now();
                poll_fn(|ctx| {
                    let timeout = if self.role.get() == Role::Idle { 20 } else { 900 };
                    if !set.borrow().get::<tcp::Socket>(self.handle).is_open()
                        || now() - started > Duration::from_secs(timeout)
                    {
                        // Preserve captures until the in-flight call finishes.
                        // The peer stays runnable even during a slow flush.
                        if self.role.get() == Role::Primary && unsafe { lab_async_busy() } != 0 {
                            return Poll::Pending;
                        }
                        Poll::Ready(())
                    } else if fut.as_mut().poll(ctx).is_ready() {
                        Poll::Ready(())
                    } else {
                        Poll::Pending
                    }
                }).await;
            }
            // Drop the pinned future and finish any device cleanup before
            // relinquishing ownership. TCP close itself never holds the slot.
            self.runnable.set(false);
            if self.role.get() == Role::Primary { files::release().await; }
            if reboot.get().is_none() {
                self.release(peer);
            }
            set.borrow_mut().get_mut::<tcp::Socket>(self.handle).close();
            let end = now() + Duration::from_secs(2);
            poll_fn(|_| {
                if now() >= end || !set.borrow().get::<tcp::Socket>(self.handle).is_open() {
                    Poll::Ready(())
                } else {
                    Poll::Pending
                }
            }).await;
            match reboot.get() {
                Some(Command::Reboot) => unsafe { lab_reboot() },
                Some(Command::PowerOff) => unsafe { lab_poweroff() },
                _ => continue,
            }
            // The C callbacks enqueue a request. A failed reset must not
            // leave the new listener marked as an authenticated primary.
            self.release(peer);
        }
    }
}

fn finish_turn(iface: &mut Interface, set: &RefCell<SocketSet<'_>>, mut runnable: bool) -> bool {
    // A borrowed poll may have consumed the only RX interrupt. Let SSH
    // inspect the resulting bytes, send credit or handshake before idling.
    let Some(delay) = transport(iface, set, &mut runnable) else { return false };
    if !runnable {
        unsafe { lab_wait(delay) };
    }
    true
}

// The boot CPU borrows this callback for one synchronous call. It never
// polls the SSH future recursively or retains a reference past that call.
struct Progress<'a, 'b> {
    iface: &'a mut Interface,
    set: &'a RefCell<SocketSet<'b>>,
    received: bool,
}
const TCP_IDLE_US: u64 = 200_000;
unsafe extern "C" fn progress(arg: *mut ()) -> u64 {
    let p = &mut *arg.cast::<Progress<'_, '_>>();
    if p.set.try_borrow_mut().is_err() {
        return TCP_IDLE_US;
    }
    transport(p.iface, p.set, &mut p.received).unwrap_or(TCP_IDLE_US)
}
fn with_transport<R>(iface: &mut Interface, set: &RefCell<SocketSet<'_>>, work: impl FnOnce() -> R) -> (R, bool) {
    let mut p = Progress { iface, set, received: false };
    unsafe { lab_transport(Some(progress), core::ptr::addr_of_mut!(p).cast()) };
    let result = work();
    unsafe { lab_transport(None, core::ptr::null_mut()) };
    (result, p.received)
}

// Run at most one RX turn. The caller owns idle and lease checks.
fn transport(iface: &mut Interface, set: &RefCell<SocketSet<'_>>, received: &mut bool) -> Option<u64> {
    let mut pkt = core::ptr::null();
    let n = unsafe { lab_read(&mut pkt) };
    if n < 0 {
        return None;
    }
    if n > 0 {
        // A positive result loans exactly one DMA slot. smoltcp can
        // inspect its IP bytes only inside poll, even if it skips receive.
        if n > 1500 || pkt.is_null() {
            unsafe { lab_release() };
            return None;
        }
        {
            let bytes = unsafe { core::slice::from_raw_parts(pkt, n as usize) };
            iface.poll(now(), &mut Link(Some(bytes)), &mut set.borrow_mut());
        }
        unsafe { lab_release() };
        *received = true;
        return Some(0);
    }
    let stamp = now();
    let mut sockets = set.borrow_mut();
    iface.poll(stamp, &mut Link(None), &mut sockets);
    Some(iface.poll_delay(stamp, &sockets)
        .map(|d| d.total_micros().min(1_000_000))
        .unwrap_or(TCP_IDLE_US))
}

#[no_mangle]
pub unsafe extern "C" fn console_run(ip: u32, keys: *const [u8; 64], seed: *const [u8; 32]) {
    if keys.is_null() {
        web::run(ip, ChaCha20Rng::from_seed(*seed));
        return;
    }
    run_ssh(ip, keys, seed);
}

// Keep the large SSH futures off the unprovisioned client stack.
#[inline(never)]
unsafe fn run_ssh(ip: u32, keys: *const [u8; 64], seed: *const [u8; 32]) {
    let k = &*keys;
    let Ok(client) = VerifyingKey::from_bytes(k[32..].try_into().unwrap()) else {
        return;
    };
    if client.is_weak() {
        return;
    }
    let mut rng = ChaCha20Rng::from_seed(*seed);
    let mut config = Config::new(HardwareAddress::Ip);
    config.random_seed = rng.next_u64();
    let mut iface = Interface::new(config, &mut Link(None), now());
    let address = Ipv4Address::from(ip.to_be_bytes());
    iface.update_ip_addrs(|ips| {
        let _ = ips.push(IpCidr::new(address.into(), 24));
    });
    let mut ctx = Context::from_waker(Waker::noop());
    let mut storage = [const { SocketStorage::EMPTY }; 4];
    let mut sockets = SocketSet::new(&mut storage[..]);
    let mut first_buf = [0; 32768];
    let mut second_buf = [0; 32768];
    let mut query = [None];
    let mut web_buf = [0u8; 20480];
    let mut web = web::Client::new(&mut sockets, &mut query, &mut web_buf);
    let a = Slot::add(&mut sockets, &mut first_buf);
    let b = Slot::add(&mut sockets, &mut second_buf);
    let set = RefCell::new(sockets);
    let mut first = core::pin::pin!(a.listen(&b, &set, address, k, client, ChaCha20Rng::from_rng(&mut rng)));
    let mut second = core::pin::pin!(b.listen(&a, &set, address, k, client, ChaCha20Rng::from_rng(&mut rng)));
    display(0);
    unsafe { lab_listen() };
    let runnable = || a.runnable.get() || b.runnable.get();
    let mut closing = false;
    loop {
        let (resume, received) = with_transport(&mut iface, &set, || {
            // Power owns the devices. Only timers, device completions and
            // TCP may run until a refused flush returns them to the user.
            if closing {
                return Some(unsafe { lab_service(0) });
            }
            if first.as_mut().poll(&mut ctx).is_ready() || second.as_mut().poll(&mut ctx).is_ready() {
                return None;
            }
            let primary = if a.role.get() == Role::Primary {
                Some(first.as_mut())
            } else if b.role.get() == Role::Primary {
                Some(second.as_mut())
            } else {
                None
            };
            // A command timer belongs to the primary only. Resume it before
            // the next RX turn and never borrow another session's callback.
            let service = unsafe { lab_service((primary.is_some() && !runnable()) as i32) };
            if service == 1 {
                if let Some(mut owner) = primary {
                    if owner.as_mut().poll(&mut ctx).is_ready() {
                        return None;
                    }
                }
            }
            Some(service)
        });
        match resume {
            None => return,
            Some(-1) => continue,
            _ => (),
        }
        let paused = closing;
        closing = resume == Some(2);
        let send = !closing && web.turn(&mut iface, &set, &mut rng);
        if !finish_turn(&mut iface, &set, send || received || (!closing && (paused || runnable()))) {
            return;
        }
    }
}
