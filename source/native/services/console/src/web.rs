//! One outbound transfer, independent of SSH, using the existing transport.
//! DNS and TCP get separate socket storage. No task borrows the stack while
//! a TLS record view is outstanding and no transport callback can re-enter it.
use super::*;
use smoltcp::socket::dns;
use smoltcp::wire::{DnsQueryType, IpAddress};
use zeroize::Zeroize;

unsafe extern "C" {
    fn lab_web_start() -> u32;
    fn lab_web_route(target: u32, port: u16) -> i32;
    fn lab_web_finish(failure: u32);
    fn nt_walltime() -> u64;
    fn native_tls_begin(seed: *const u8, now: u64) -> i32;
    fn native_tls_io(ptr: *mut *mut u8, len: *mut u32) -> i32;
    fn native_tls_ack(op: i32, count: u32);
}

enum Step {
    Park,
    Again,
    Finished,
}

enum Phase {
    Idle,
    Resolver(u32),
    Lookup(dns::QueryHandle),
    Route(Ipv4Address, u16),
    Connect,
    Transfer,
}

pub(super) struct Client {
    tcp: SocketHandle,
    dns: SocketHandle,
    phase: Phase,
    end: Instant,
}

impl Client {
    pub(super) fn new<'a>(
        set: &mut SocketSet<'a>,
        query: &'a mut [Option<dns::DnsQuery>],
        buf: &'a mut [u8],
    ) -> Self {
        let (rx, tx) = buf.split_at_mut(16384);
        let mut tcp = tcp::Socket::new(tcp::SocketBuffer::new(rx), tcp::SocketBuffer::new(tx));
        tcp.set_nagle_enabled(false);
        tcp.set_ack_delay(None);
        Self {
            tcp: set.add(tcp),
            dns: set.add(dns::Socket::new(&[], query)),
            phase: Phase::Idle,
            end: Instant::from_millis(0),
        }
    }

    // One phase per engine turn. False parks until RX or a stack deadline.
    pub(super) fn turn(
        &mut self,
        iface: &mut Interface,
        set: &RefCell<SocketSet<'_>>,
        rng: &mut ChaCha20Rng,
    ) -> bool {
        if matches!(self.phase, Phase::Idle) {
            let resolver = unsafe { lab_web_start() };
            if resolver == 0 {
                return false;
            }
            self.phase = Phase::Resolver(resolver);
            self.end = now() + Duration::from_secs(18);
        }
        let mut sockets = set.borrow_mut();
        let result = if now() >= self.end {
            if let Phase::Lookup(q) = self.phase {
                sockets.get_mut::<dns::Socket>(self.dns).cancel_query(q);
            }
            Err(5)
        } else {
            self.step(iface, &mut sockets, rng)
        };
        match result {
            Ok(Step::Park) => false,
            Ok(Step::Again) => true,
            result => {
                let code = result.err().unwrap_or(0);
                let tcp = sockets.get_mut::<tcp::Socket>(self.tcp);
                tcp.abort();
                self.phase = Phase::Idle;
                unsafe { lab_web_finish(code) };
                true
            }
        }
    }

    fn step(
        &mut self,
        iface: &mut Interface,
        set: &mut SocketSet<'_>,
        rng: &mut ChaCha20Rng,
    ) -> Result<Step, u32> {
        let tcp = set.get_mut::<tcp::Socket>(self.tcp);
        match self.phase {
            Phase::Idle => return Ok(Step::Park),
            Phase::Resolver(server) => {
                match unsafe { lab_web_route(server, 0) } {
                    1 => (),
                    0 => return Ok(Step::Park),
                    _ => return Err(1),
                }
                let resolver = set.get_mut::<dns::Socket>(self.dns);
                resolver.update_servers(&[Ipv4Address::from(server.to_be_bytes()).into()]);
                let query = resolver
                    .start_query(iface.context(), "terrafirma2026.github.io", DnsQueryType::A)
                    .map_err(|_| 2u32)?;
                self.phase = Phase::Lookup(query);
            }
            Phase::Lookup(q) => {
                let resolver = set.get_mut::<dns::Socket>(self.dns);
                let result = match resolver.get_query_result(q) {
                    Err(dns::GetQueryResultError::Pending) => return Ok(Step::Park),
                    Err(_) => return Err(2),
                    Ok(addrs) => addrs,
                };
                let Some(&IpAddress::Ipv4(ip)) = result.first() else {
                    return Err(2);
                };
                let port = 49152 | (rng.next_u32() as u16 & 0x3fff);
                self.phase = Phase::Route(ip, port);
            }
            Phase::Route(ip, port) => {
                match unsafe { lab_web_route(u32::from_be_bytes(ip.octets()), port) } {
                    1 => (),
                    0 => return Ok(Step::Park),
                    _ => return Err(1),
                }
                tcp.connect(iface.context(), (ip, 443), port)
                    .map_err(|_| 3u32)?;
                self.phase = Phase::Connect;
            }
            Phase::Connect => {
                if tcp.state() == tcp::State::SynSent {
                    return Ok(Step::Park);
                }
                if !tcp.may_send() {
                    return Err(3);
                }
                let mut entropy = [0u8; 32];
                rng.fill_bytes(&mut entropy);
                let ready = unsafe { native_tls_begin(entropy.as_ptr(), nt_walltime()) };
                entropy.zeroize();
                if ready != 1 {
                    return Err(4);
                }
                self.phase = Phase::Transfer;
            }
            Phase::Transfer => {
                let mut ptr = core::ptr::null_mut();
                let mut n = 0;
                let op = unsafe { native_tls_io(&mut ptr, &mut n) };
                match op {
                    0 => return Ok(Step::Finished), // complete
                    3 => return Ok(Step::Again),
                    1 | 2 if !ptr.is_null() && n > 0 && n <= 32768 => (),
                    _ => return Err(4),
                }
                let count = if op == 1 {
                    if !tcp.may_send() {
                        return Err(3);
                    }
                    if !tcp.can_send() {
                        return Ok(Step::Park);
                    }
                    let bytes = unsafe { core::slice::from_raw_parts(ptr, n as usize) };
                    tcp.send_slice(bytes).map_err(|_| 3u32)?
                } else {
                    if !tcp.may_recv() {
                        return Err(3);
                    }
                    if !tcp.can_recv() {
                        return Ok(Step::Park);
                    }
                    let bytes = unsafe { core::slice::from_raw_parts_mut(ptr, n as usize) };
                    tcp.recv_slice(bytes).map_err(|_| 3u32)?
                };
                if count == 0 {
                    return Ok(Step::Park);
                }
                unsafe { native_tls_ack(op, count as u32) };
            }
        }
        Ok(Step::Again)
    }
}

#[inline(never)]
pub(super) fn run(ip: u32, mut rng: ChaCha20Rng) {
    let mut config = Config::new(HardwareAddress::Ip);
    config.random_seed = rng.next_u64();
    let mut iface = Interface::new(config, &mut Link(None), now());
    iface.update_ip_addrs(|ips| {
        let _ = ips.push(IpCidr::new(Ipv4Address::from(ip.to_be_bytes()).into(), 32));
    });
    let mut storage = [const { SocketStorage::EMPTY }; 2];
    let mut sockets = SocketSet::new(&mut storage[..]);
    let mut query = [None];
    let mut buf = [0u8; 20480];
    let mut client = Client::new(&mut sockets, &mut query, &mut buf);
    let set = RefCell::new(sockets);
    loop {
        let (mode, received) = with_transport(&mut iface, &set, || unsafe { lab_service(0) });
        let work = mode != 2 && client.turn(&mut iface, &set, &mut rng);
        if !finish_turn(&mut iface, &set, received || work) {
            return;
        }
    }
}
