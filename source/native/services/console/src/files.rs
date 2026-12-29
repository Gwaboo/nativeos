// SFTP v3 and console paths resolve relative to one virtual root.
use super::*;
type Res<T> = Result<T, u32>;
unsafe extern "C" {
    fn ws_ready() -> i32;
    fn ws_remote_open(p: *const u8, flags: u32, handle: *mut u32) -> u32;
    fn ws_remote_close(h: u32) -> u32;
    fn ws_remote_end();
    fn ws_remote_active() -> i32;
    fn ws_remote_stat(p: *const u8, h: u32, a: *mut u32) -> u32;
    fn ws_remote_next(h: u32, name: *mut u8, a: *mut u32) -> u32;
    fn ws_remote_io(h: u32, write: i32, pos: u64, b: *mut u8, len: u32, done: *mut u32) -> u32;
    fn ws_change(op: u32, p: *const u8, to: *const u8) -> u32;
}
pub fn ready() -> bool {
    unsafe { ws_ready() != 0 }
}
// Close on the primary task. A dropped channel follows this path from
// its listener. A whole-link loss also has a final C-side cleanup.
pub(super) async fn release() {
    if unsafe { ws_remote_active() } != 0 {
        unsafe { offload(|| ws_remote_end()) }.await;
    }
}
fn check(r: u32) -> Res<()> {
    if r == 0 {
        Ok(())
    } else {
        Err(r)
    }
}
fn component(b: &[u8]) -> bool {
    !b.is_empty()
        && b.len() <= 255
        && !b.starts_with(b" ")
        && !b.ends_with(b" ")
        && !b.ends_with(b".")
        && b.iter()
            .all(|x| x.is_ascii_alphanumeric() || b" ._-+@()".contains(x))
}
struct Path([u8; 512], usize);
impl Path {
    fn new(b: &[u8]) -> Res<Self> {
        let mut p = Self([0; 512], 0);
        // Relative file paths preserve the original workspace convention.
        if !b.starts_with(b"/") && !b.is_empty() && b != b"." {
            p.0[..10].copy_from_slice(b"/workspace");
            p.1 = 10;
        }
        for v in b.split(|x| *x == b'/') {
            if v.is_empty() || v == b"." {
                continue;
            }
            if !component(v) || p.1 + v.len() + 1 >= 512 {
                return Err(3);
            }
            p.0[p.1] = b'/';
            p.1 += 1;
            p.0[p.1..p.1 + v.len()].copy_from_slice(v);
            p.1 += v.len();
        }
        if p.1 == 0 {
            p.0[0] = b'/';
            p.1 = 1;
        }
        Ok(p)
    }
    fn ptr(&self) -> *const u8 {
        self.0.as_ptr()
    }
    fn virtual_name(&self) -> &[u8] {
        &self.0[..self.1]
    }
    async fn open(&self, flags: u32) -> Res<u32> {
        let mut h = 0;
        check(unsafe { offload(|| ws_remote_open(self.ptr(), flags, &mut h)) }.await)?;
        Ok(h)
    }
    async fn stat(&self) -> Res<[u32; 3]> {
        let mut a = [0; 3];
        check(unsafe { offload(|| ws_remote_stat(self.ptr(), 0, a.as_mut_ptr())) }.await)?;
        Ok(a)
    }
}
// Share one budget across each command, including filtered directory entries.
// Hand the executor a turn after 32 KiB or at most eight small operations.
// Buffered work remains runnable until the next poll, so no idle wait is needed.
const FILE_TURN: usize = 32 * 1024;
struct Batch<'a> {
    runnable: &'a core::cell::Cell<bool>,
    bytes: usize,
}
impl Batch<'_> {
    async fn reserve(&mut self, bytes: usize) {
        if self.bytes != 0 && bytes > FILE_TURN - self.bytes {
            self.yield_turn().await;
        }
    }
    async fn charge(&mut self, bytes: usize) {
        self.bytes += bytes.max(4096);
        if self.bytes >= FILE_TURN {
            self.yield_turn().await;
        }
    }
    async fn yield_turn(&mut self) {
        self.bytes = 0;
        poll_fn(|_| {
            if self.runnable.replace(!self.runnable.get()) {
                Poll::Ready(())
            } else {
                Poll::Pending
            }
        }).await;
    }
}
async fn next(h: u32, name: &mut [u8; 256], batch: &mut Batch<'_>) -> Res<(usize, [u32; 3])> {
    let mut a = [0; 3];
    loop {
        match unsafe { offload(|| ws_remote_next(h, name.as_mut_ptr(), a.as_mut_ptr())) }.await {
            9 => {} // NTFS skipped filtered names or an unsupported inode.
            0 => {
                let n = name.iter().position(|&x| x == 0).ok_or(4u32)?;
                if component(&name[..n]) {
                    return Ok((n, a));
                }
            }
            r => return Err(r),
        }
        batch.charge(0).await;
    }
}
// Internal status 9 means that FatFs advanced the seek cursor only.
// Resume with the same handle and original range. Unplug invalidates it.
async fn read(h: u32, pos: u64, b: &mut [u8], batch: &mut Batch<'_>) -> Res<usize> {
    batch.reserve(b.len()).await;
    loop {
        let mut n = 0;
        match unsafe { offload(|| ws_remote_io(h, 0, pos, b.as_mut_ptr(), b.len() as u32, &mut n)) }.await {
            9 => batch.yield_turn().await,
            0 => return Ok(n as usize),
            r => return Err(r),
        }
    }
}
// Keep the original packet pinned. Each call validates the entire remaining
// range and completes at most one turn. No FatFs frame survives the yield.
async fn save(h: u32, mut pos: u64, mut b: &[u8], batch: &mut Batch<'_>) -> Res<()> {
    batch.reserve(b.len()).await;
    loop {
        let mut n = 0;
        match unsafe { offload(|| ws_remote_io(h, 1, pos, b.as_ptr() as *mut u8, b.len() as u32, &mut n)) }.await {
            9 => { batch.yield_turn().await; continue; }
            0 => {}
            r => return Err(r),
        }
        let done = n as usize;
        if done != b.len().min(FILE_TURN) {
            return Err(4);
        }
        if done == b.len() {
            return Ok(());
        }
        b = &b[done..];
        // Append ignores the caller's offset. All other offsets were range checked.
        pos = pos.wrapping_add(n.into());
        batch.yield_turn().await;
    }
}
fn problem(r: u32) -> &'static str {
    match r {
        0 => "OK",
        1 => "EOF",
        2 => "No such file",
        3 => "Access denied",
        5 => "Bad packet",
        8 => "Unsupported",
        _ => "File operation failed",
    }
}
pub async fn cli(line: &[u8], o: &mut Reply, runnable: &core::cell::Cell<bool>) -> bool {
    let line = core::str::from_utf8(line).unwrap_or("");
    let (cmd, arg) = line.split_once(' ').unwrap_or((line, ""));
    let result: Res<()> = async {
        if !ready() {
            return Err(4);
        }
        let mut batch = Batch { runnable, bytes: 0 };
        match cmd {
            "ls" => {
                let h = Path::new(arg.as_bytes())?.open(64).await?;
                let mut name = [0; 256];
                loop {
                    match next(h, &mut name, &mut batch).await {
                        Ok((n, a)) => {
                            if o.len + 300 > o.bytes.len() {
                                let _ = writeln!(o, "[more entries via SFTP]\r");
                                break;
                            }
                            let _ = writeln!(
                                o,
                                "{:>10} {}{}\r",
                                ((a[2] as u64)<<32) | a[0] as u64,
                                core::str::from_utf8(&name[..n]).unwrap_or(""),
                                if a[1] & 0o40000 != 0 { "/" } else { "" }
                            );
                        }
                        Err(1) => break,
                        Err(r) => return Err(r),
                    }
                    batch.charge(0).await;
                }
            }
            "cat" => {
                let h = Path::new(arg.as_bytes())?.open(1).await?;
                let mut buf = [0; 4097];
                let n = match read(h, 0, &mut buf, &mut batch).await {
                    Err(1) => 0,
                    x => x?,
                };
                for &c in &buf[..n.min(4096)] {
                    if c == b'\r' {
                        continue;
                    }
                    if c == b'\n' {
                        let _ = o.write_str("\r");
                    }
                    let _ = o.write_char(match c {
                        b'\n' => '\n',
                        32..=126 | 9 => c as char,
                        _ => '.',
                    });
                }
                let _ = o.write_str(if n > 4096 {
                    "\r\n[preview only, use SFTP]\r\n"
                } else {
                    "\r\n"
                });
            }
            "write" | "save" => {
                let (path, text) = arg.split_once(' ').ok_or(5u32)?;
                let h = Path::new(path.as_bytes())?.open(2 | 8 | 16).await?;
                save(h, 0, text.as_bytes(), &mut batch).await?;
                check(unsafe { offload(|| ws_remote_close(h)) }.await)?;
                let _ = writeln!(o, "Saved {} bytes\r", text.len());
            }
            _ => return Err(8),
        }
        Ok(())
    }.await;
    release().await;
    if let Err(r) = result {
        let _ = writeln!(o, "{}\r", problem(r));
        false
    } else {
        true
    }
}
struct Packet<'a>(&'a [u8]);
impl<'a> Packet<'a> {
    fn take(&mut self, n: usize) -> Res<&'a [u8]> {
        let (b, rest) = self.0.split_at_checked(n).ok_or(5u32)?;
        self.0 = rest;
        Ok(b)
    }
    fn u32(&mut self) -> Res<u32> {
        Ok(u32::from_be_bytes(self.take(4)?.try_into().unwrap()))
    }
    fn offset(&mut self) -> Res<u64> {
        Ok(u64::from_be_bytes(self.take(8)?.try_into().unwrap()))
    }
    fn string(&mut self) -> Res<&'a [u8]> {
        let n = self.u32()?;
        self.take(n as usize)
    }
    fn path(&mut self) -> Res<Path> {
        Path::new(self.string()?)
    }
    fn handle(&mut self) -> Res<u32> {
        let h = u32::from_be_bytes(self.string()?.try_into().map_err(|_| 5u32)?);
        if h == 0 {
            Err(4)
        } else {
            Ok(h)
        }
    }
    fn attrs(&mut self) -> Res<()> {
        let f = self.u32()?;
        if f & !15 != 0 {
            return Err(8);
        }
        for (flag, n) in [(1, 8), (2, 8), (4, 4), (8, 8)] {
            if f & flag != 0 {
                self.take(n)?;
            }
        }
        self.end()
    }
    fn end(&self) -> Res<()> {
        if self.0.is_empty() {
            Ok(())
        } else {
            Err(5)
        }
    }
}
// Responses contain one bounded name or up to 32 KiB of file data.
struct Out([u8; FILE_TURN + 64], usize);
impl Out {
    fn put(&mut self, b: &[u8]) {
        self.0[self.1..self.1 + b.len()].copy_from_slice(b);
        self.1 += b.len()
    }
    fn word(&mut self, x: u32) {
        self.put(&x.to_be_bytes())
    }
    fn string(&mut self, b: &[u8]) {
        self.word(b.len() as u32);
        self.put(b)
    }
    fn start(&mut self, op: u8, id: u32) {
        self.1 = 4;
        self.put(&[op]);
        self.word(id)
    }
    fn attrs(&mut self, a: [u32; 3]) {
        self.word(5);
        self.word(a[2]);
        self.word(a[0]);
        self.word(a[1])
    }
    fn name(&mut self, id: u32, b: &[u8], a: [u32; 3]) {
        self.start(104, id);
        self.word(1);
        self.string(b);
        self.string(b);
        self.attrs(a)
    }
    fn finish(&mut self) -> &[u8] {
        self.0[..4].copy_from_slice(&((self.1 - 4) as u32).to_be_bytes());
        &self.0[..self.1]
    }
}
async fn process(op: u8, id: u32, mut p: Packet<'_>, o: &mut Out, batch: &mut Batch<'_>) -> Res<()> {
    if !ready() {
        return Err(4);
    }
    match op {
        3 | 11 => {
            let path = p.path()?;
            let flags = if op == 11 {
                p.end()?;
                64
            } else {
                let f = p.u32()?;
                if f > 63 {
                    return Err(8);
                }
                p.attrs()?;
                f
            };
            let h = path.open(flags).await?;
            o.start(102, id);
            o.string(&h.to_be_bytes());
        }
        4 => {
            let h = p.handle()?;
            p.end()?;
            return Err(unsafe { offload(|| ws_remote_close(h)) }.await);
        }
        5 => {
            let h = p.handle()?;
            let pos = p.offset()?;
            let n = (p.u32()? as usize).min(FILE_TURN);
            p.end()?;
            let got = read(h, pos, &mut o.0[13..13 + n], batch).await?;
            o.start(103, id);
            o.word(got as u32);
            o.1 += got;
        }
        6 => {
            let h = p.handle()?;
            let pos = p.offset()?;
            let b = p.string()?;
            p.end()?;
            save(h, pos, b, batch).await?;
            return Err(0);
        }
        7 | 17 => {
            let path = p.path()?;
            p.end()?;
            o.start(105, id);
            o.attrs(path.stat().await?)
        }
        8 => {
            let h = p.handle()?;
            p.end()?;
            let mut a = [0; 3];
            check(unsafe { offload(|| ws_remote_stat(core::ptr::null(), h, a.as_mut_ptr())) }.await)?;
            o.start(105, id);
            o.attrs(a)
        }
        12 => {
            let h = p.handle()?;
            p.end()?;
            let mut name = [0; 256];
            let (n, a) = next(h, &mut name, batch).await?;
            o.name(id, &name[..n], a);
        }
        13..=15 | 18 => {
            let path = p.path()?;
            let dest = if op == 18 { Some(p.path()?) } else { None };
            if op == 14 {
                p.attrs()?
            } else {
                p.end()?
            }
            return Err(unsafe { offload(|| {
                ws_change(
                    op.into(),
                    path.ptr(),
                    dest.as_ref().map_or(core::ptr::null(), Path::ptr),
                )
            }) }.await);
        }
        16 => {
            let path = p.path()?;
            p.end()?;
            o.name(id, path.virtual_name(), path.stat().await?)
        }
        _ => return Err(8),
    }
    Ok(())
}
pub async fn run<T: Behavior>(
    mut ch: zssh::Channel<'_, '_, T>,
    runnable: &core::cell::Cell<bool>,
) -> Result<(), TransportError<T>> {
    let mut b = [0; 131072];
    let mut o = Out([0; FILE_TURN + 64], 0);
    let mut initialized = false;
    let mut batch = Batch { runnable, bytes: 0 };
    loop {
        let mut header = [0; 4];
        let got = ch.read_exact_stdin(&mut header).await?;
        if got == 0 {
            release().await;
            return ch.exit(0).await;
        }
        let n = u32::from_be_bytes(header) as usize;
        if got != 4 || n < 5 || n > b.len() || ch.read_exact_stdin(&mut b[..n]).await? != n {
            release().await;
            return ch.exit(1).await;
        }
        let id = u32::from_be_bytes(b[1..5].try_into().unwrap());
        if !initialized {
            if b[0] != 1 || id < 3 {
                release().await;
                return ch.exit(1).await;
            }
            initialized = true;
            o.start(2, 3);
        } else if let Err(r) = process(b[0], id, Packet(&b[5..n]), &mut o, &mut batch).await {
            o.start(101, id);
            o.word(r);
            o.string(problem(r).as_bytes());
            o.string(b"");
        }
        ch.write_all_stdout(o.finish()).await?;
        batch.charge(n + o.1).await;
    }
}
