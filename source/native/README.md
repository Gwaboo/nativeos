# Native

Native is a freestanding x86-64 EFI application. The boot menu and Windows loader are separate. See the [project guide](../../README.md) for the build commands, key setup, console commands and recovery steps.

## Startup

1. [Boot](boot/entry.h) prepares the framebuffer, memory, processor information and console credentials while firmware services are available.
2. After leaving UEFI boot services, [run](native.c) paints the first desktop frame, starts storage, sets up the CPUs and enters the network loop.
3. [Network startup](network/dhcp.h) starts USB while the Realtek PHY settles. With no supported NIC, the desktop and local USB service continue offline. With a NIC but no cable, Native waits for a link. DHCP retries use deadlines so the desktop can keep drawing.
4. A matching ACK enables the IP services. [The console bridge](services/console.h) runs one client at a time. After a link loss, reconnect with the same key once the desktop shows an address and port again. Check the file after an interrupted transfer.

## Source map

| Directory | Responsibility |
| --- | --- |
| [platform](platform) | PCI discovery, reset and board policy. Check [optiplex.h](platform/optiplex.h) before changing disk or power settings. |
| [core](core) | Memory, CPU workers, interrupt delivery and timer deadlines |
| [drivers](drivers) | Ethernet DMA and interrupts, NVMe and USB |
| [display](../display) | Shared graphics output, font rasterization, scene recording and strip composition |
| [network](network) | Ethernet frames, ARP, ICMP, DHCP and the current TCP connection's return address |
| [services](services) | C board and console interfaces, Rust SSH and SFTP service |
| [filesystem](filesystem) | Volume access and filesystem adapters, including FatFs and NTFS-3G |
| [ui](ui) | Desktop, windows, settings, charts and USB status |
| [tests](tests) | Host tests, fixtures and VM checks |

The boot processor owns packet processing and display updates. Interrupts wake it. The earliest timer deadline covers charts, telemetry, USB, DHCP or TCP. Link changes invalidate the old lease and session. Native reads the NIC's own MAC from hardware. The workstation authenticates with its Ed25519 key and can change adapters without updating the Dell.

## Development

Set the release version in [Cargo.toml](services/console/Cargo.toml) and update Cargo.lock. The build and checks call [version.sh](version.sh) to generate the C version strings.

Run [check.sh](check.sh) for host checks including DHCP retries, delayed replies, connection routing and display states. [check-storage.sh](check-storage.sh) runs a test image under QEMU with synthetic media. [check-dual.sh](services/console/check-dual.sh) exercises the console over an isolated network. Keep VM hooks in [tests/vm.h](tests/vm.h) behind NATIVE_VM_TEST. A real cable test also requires observing the physical link drop and a new DHCP ACK on the same boot.

## Desktop internals

[Desktop](ui/desktop) owns the application state. The xHCI path queues HID input. Core 0 drains it outside the controller handler so opening a folder cannot recursively enter the USB driver. A single window per app shares focus, title bar, taskbar, resize and menu handling. The US keyboard map covers printable ASCII. The clock advances from firmware time sampled at launch.

Files reads 16 entries per page, releases handles after each operation and refuses changes during an SFTP transfer. Text preview reads up to 3,456 bytes or 48 lines. Navigation keeps eight history entries. The local console has 96 lines of scrollback. Use SSH for administration and SFTP for uploads.

The [renderer](../display/README.md) records layers shared by every desktop view. System shares the Settings layout. Monitor draws memory and CPU history using one chart routine. The desktop can suppress chart painting while no chart is visible. Network, hardware and clock updates keep running independently of which window has focus.
