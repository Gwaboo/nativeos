# NativeOS

NativeOS is a bare-metal desktop for **32-bit and 64-bit x86 PCs**. It boots through BIOS or UEFI. After the bootloader hands over control, NativeOS runs its own drivers, event loop and window system directly on the hardware.

[Desktop tour](https://terrafirma2026.github.io/nativeos/#desktop) · [Installation guide](https://terrafirma2026.github.io/nativeos/install.html) · [Source map](source/native/README.md) · [Roadmap](source/native/design/README.md#stage-checklist)

<p align="center">
  <a href="docs/assets/task-manager.webp"><img src="docs/assets/task-manager.webp" width="560" alt="NativeOS desktop with Task Manager showing open apps and CPU use"></a>
</p>

## Choose an ISO

| Build | Firmware | Start the desktop |
| --- | --- | --- |
| [Universal](source/native/boot/multiboot/README.md#reproduce) | BIOS, 32-bit UEFI or 64-bit UEFI | Select **NativeOS Live** or wait 5 seconds. |
| [Portable](GUIDE.md#build-the-portable-iso) | 64-bit UEFI | Press `l` for **Run Live** or wait 8 seconds. |

**Universal** selects the desktop for your CPU. A 64-bit processor with 32-bit UEFI runs the 64-bit desktop. Both previews need Secure Boot off on UEFI. [Try Portable in QEMU](GUIDE.md#try-the-desktop-in-qemu) to leave your PC’s firmware settings alone.

**Live** keeps the workspace in 32 MiB of RAM. Files disappear at shutdown. Install to NVMe or direct SATA AHCI to keep them across boots. Linux runs the installer and the optional x64 UEFI Debug environment. It stays on the ISO.

- **[BIOS or 32-bit UEFI](https://terrafirma2026.github.io/nativeos/install.html#universal)** requires a dedicated, fully zeroed drive. BIOS also requires 512-byte logical sectors.
- **[64-bit UEFI](https://terrafirma2026.github.io/nativeos/install.html#x64)** supports shared disks, partition resizing, updates and rollback. A USB installation uses a temporary workspace.

Back up your files and recovery keys before changing partitions.

## Desktop

Press the **Windows key** for Start, **F8** for Computer, **F7** for Notepad or **Ctrl+Shift+Esc** for Task Manager. Both builds support PS/2 and xHCI USB keyboards and mice.

The **i686** desktop runs on one core and supports a persistent boot volume. External drives, networking, audio, TinyCC and x64 driver packages remain unavailable on i686. See the [hardware requirements](source/native/boot/multiboot/README.md#hardware-and-input) before installing.

On **x86-64**, you can [write and run C in Notepad](source/native/dev/README.md#a-window-in-c), use supported USB drives and [assign jobs to worker cores](source/native/core/ENGINE.md).
