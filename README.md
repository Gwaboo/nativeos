# NativeOS

**NativeOS is a bare-metal desktop for x86-64 PCs.** UEFI loads the boot menu. In Live and installed modes, NativeOS calls `ExitBootServices()` and manages memory, interrupts, devices and the display without a host kernel.

[Desktop tour](https://terrafirma2026.github.io/nativeos/#desktop) · [Build the ISO](GUIDE.md#build-the-portable-iso) · [Installation guide](https://terrafirma2026.github.io/nativeos/install.html) · [Source map](source/native/README.md) · [Roadmap](source/native/design/README.md#stage-checklist)

<p align="center">
  <a href="docs/assets/task-manager.webp"><img src="docs/assets/task-manager.webp" width="640" alt="NativeOS Live at 1920 x 1080 and 100% scale in QEMU with Task Manager showing open apps and CPU use"></a>
</p>

## Boot the NativeOS ISO

The unsigned preview requires [Secure Boot off](GUIDE.md#secure-boot). [Try it in QEMU](GUIDE.md#try-the-desktop-in-qemu) to leave your PC’s firmware settings unchanged.

**Run Live** starts after eight seconds. Press ↑ or ↓ to stop the countdown, then Enter to start the selected mode.

| Key | Action |
| --- | --- |
| `l` | **Run Live** boots directly on hardware. The 32 MiB RAM workspace clears at shutdown. |
| `d` | **[Debug](source/native/media/README.md#debug)** runs NativeOS in a VM on a temporary Linux host. |
| `i` | **[Install](source/native/media/README.md#install-to-a-drive)** opens the installer, update and rollback tools. Linux stays on the ISO. |
| `u` | **Refresh catalogue** before starting Live. The bundled copy works offline. |
| `x` or Esc | **Exit** to UEFI. |

## Desktop

Press the **Windows key** for Start or **Ctrl+Shift+Esc** for Task Manager. Choose [Performance](docs/assets/performance.webp) to see CPU and memory use. The [event engine](source/native/core/ENGINE.md) handles the desktop and devices on core 0. You choose which worker cores run other jobs.

You can [write and run C in Notepad](source/native/dev/README.md#a-window-in-c) using the bundled TinyCC compiler. See [desktop shortcuts and examples](GUIDE.md#desktop-shortcuts).

## Hardware

Open [Device Manager](docs/assets/devices.webp) in Settings to see detected hardware. Supported devices include xHCI USB controllers, Realtek RTL8168H Ethernet, NVMe and SATA AHCI drives.

**Back up your files and recovery keys before changing partitions.** NVMe and direct SATA installations keep your workspace on disk. USB installations use a temporary RAM workspace.

## Build and test

Follow the [setup guide](GUIDE.md#build-and-test) on x86-64 Linux or WSL. The build produces `source/native/build/portable/NativeOS.iso`.
