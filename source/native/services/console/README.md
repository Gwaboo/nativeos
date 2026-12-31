# Network services on x86-64

Native owns Ethernet, ARP, DHCP and ICMP. The IP interface in
[`console.c`](console.c) passes IPv4 packets to lwIP. The event engine supplies
the clock and wakes the interface on traffic or the next deadline.
[`web.h`](web.h) shares this interface for DNS and the BearSSL catalogue client.
Without a key pair only the outbound client runs.

With keys, SSH listens on TCP 2222. The first authenticated session can run
commands or use SFTP. The second can observe status. Each session parks on a
192 KiB stack while it waits. Only the primary session owns the shared 128 KiB
SFTP buffer. A disconnect drains pending device callbacks before reusing that
stack. The combined network stack reservation is 768 KiB with keys or 256 KiB
for the web client alone.

## Source and tests

[`units.sh`](units.sh) lists the C sources compiled from two trimmed source
archives in `vendor/`. The archives retain paths relative to
[`lwIP 2.2.1`](https://github.com/lwip-tcpip/lwip/tree/STABLE-2_2_1_RELEASE/src)
and `src/libsodium/` in [libsodium 1.0.22](https://download.libsodium.org/libsodium/releases/libsodium-1.0.22.tar.gz).
The SSH protocol code adapts the project's zssh subset. Its licence and the two
library licences ship with the ISO. Native uses libsodium for public-key
operations, packet encryption and catalogue signature verification.

Run the following from `source/native`. The SSH fixtures need network namespace
and TUN access. They create temporary keys and disposable filesystem images.

```sh
unshare -n bash services/console/check.sh
unshare -n bash services/console/check-dual.sh
bash packages/check.sh
```

After a build, `bash network/https/check-live.sh` exercises the public catalogue.
