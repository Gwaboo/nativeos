# Native

Native is a freestanding x86-64 EFI application. The boot menu and Windows loader are separate. See the [project guide](../../README.md) for the build commands, key setup, console commands and recovery steps.

## Startup

1. [Boot](boot/entry.h) prepares the framebuffer, memory, processor information and console credentials while firmware services are available.
2. After leaving UEFI boot services, [run](native.c) paints the first dashboard frame, starts storage, sets up the CPUs and enters the network loop.
3. [Network startup](network/dhcp.h) starts USB while the Realtek PHY settles. With no supported NIC, the dashboard and local USB service continue offline. With a NIC but no cable, Native waits for a link. DHCP retries use deadlines so the dashboard can keep drawing.
4. A matching ACK enables the IP services. [The console bridge](services/console.h) runs one client at a time. After a link loss, reconnect with the same key once the dashboard shows an address and port again. Check the file after an interrupted transfer.

## Source map

| Directory | Responsibility |
| --- | --- |
| [platform](platform) | PCI discovery, reset and board policy. Check [optiplex.h](platform/optiplex.h) before changing disk or power settings. |
| [core](core) | Memory, CPU workers, interrupt delivery and timer deadlines |
| [drivers](drivers) | Display, Ethernet DMA and interrupts, NVMe and USB |
| [network](network) | Ethernet frames, ARP, ICMP, DHCP and the current TCP connection's return address |
| [services](services) | C board and console interfaces, Rust SSH and SFTP service |
| [filesystem](filesystem) | Volume access and filesystem adapters, including FatFs and NTFS-3G |
| [ui](ui) | Dashboard, charts, volume rows and USB status |
| [tests](tests) | Host tests, fixtures and VM checks |

The boot processor owns packet processing and display updates. Interrupts wake it. The earliest timer deadline covers charts, telemetry, USB, DHCP or TCP. Link changes invalidate the old lease and session. Native reads the NIC's own MAC from hardware. The workstation authenticates with its Ed25519 key and can change adapters without updating the Dell.

## Development

Set the release version in [Cargo.toml](services/console/Cargo.toml) and update Cargo.lock. The build and checks call [version.sh](version.sh) to generate the C version strings.

Run [check.sh](check.sh) for host checks including DHCP retries, delayed replies, connection routing and display states. [check-storage.sh](check-storage.sh) runs a test image under QEMU with synthetic media. [check-dual.sh](services/console/check-dual.sh) exercises the console over an isolated network. Keep VM hooks in [tests/vm.h](tests/vm.h) behind NATIVE_VM_TEST. A real cable test also requires observing the physical link drop and a new DHCP ACK on the same boot.
