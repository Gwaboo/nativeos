# NativeOS

A lightweight desktop that boots through UEFI and runs directly on x86-64 PC hardware. In Live and installed modes, NativeOS runs its own drivers, event loop and window system without a host kernel.

[Desktop tour](https://terrafirma2026.github.io/nativeos/) · [Boot modes](#boot-the-nativeos-iso) · [Source map](source/native/README.md) · [Roadmap](source/native/design/README.md)

[![NativeOS desktop showing storage and CPU activity](docs/assets/together.webp)](https://terrafirma2026.github.io/nativeos/#desktop)

## Desktop

Press the Windows key to open Start. Browse drives in **Computer**, manage files in **Files**, edit text in **Notepad** or watch CPU and memory activity in **Monitor**. Open **Console** and type `help` for commands.

The [event engine](source/native/core/ENGINE.md) runs the desktop and device events on core 0. You choose which worker cores run additional jobs. One-shot timers use TSC deadlines in ticks; relative delays can be specified in ticks, nanoseconds, microseconds, milliseconds or seconds.

## Hardware

NativeOS discovers devices at boot. The desktop works offline. Current [drivers](source/native/drivers) include xHCI for USB, Realtek RTL8168H Ethernet and portable storage on NVMe and SATA AHCI. The Dell OptiPlex 3050 is the reference PC for hardware measurements.

## Boot the NativeOS ISO

The [preview ISO](source/native/media/README.md) is unsigned and requires [Secure Boot off](GUIDE.md#secure-boot). Try it in a UEFI virtual machine to keep your PC’s firmware settings unchanged.

![NativeOS 21.19 ISO boot menu showing Run Live, Debug, Install and Exit](docs/assets/boot/installer.png)

**Run Live** starts after eight seconds. Press ↑ or ↓ to stop the countdown and select a mode, then press Enter.

| Key | Mode | What happens |
| --- | --- | --- |
| `l` | Run Live | Run directly on the hardware. The 32 MiB RAM workspace clears at shutdown. |
| `d` | [Debug](source/native/media/README.md#debug) | Start a temporary Linux host and run the same NativeOS desktop in QEMU with virtual devices. |
| `i` | Install | Choose a drive or prepared partition, apply an update or roll back. |
| `x` or Esc | Exit | Return to UEFI firmware. |

Press `u` to refresh the app catalogue before starting Live. To install to a drive, press `i` then `d` and follow the [illustrated installation guide](https://terrafirma2026.github.io/nativeos/install.html).

### Install alongside an existing system

Choose a fixed NVMe or direct SATA AHCI drive with 512-byte logical sectors. The [installer](source/native/media/README.md#install-to-a-drive) lists the partitions on that drive and previews the exact space it would use. A blank drive or an unallocated gap on a standard GPT disk needs no preparation. NativeOS creates its own FAT32 EFI partition. Existing NTFS, Linux and EFI partitions can stay in place.

If you need to make room, the installer can shrink a supported FAT32 data partition with a free tail. For NTFS or ext4 use the [offline helper](source/native/media/partition/README.md) from Ubuntu Live. **Back up your files and recovery keys before changing partitions.** Check the drive identity and size, then type the requested confirmation. The installer reads back the disk layout and files. Adding a UEFI boot entry needs separate approval.

Choose NativeOS from firmware to see the two-second startup menu. It can also launch Windows when one Windows Boot Manager is detected on a supported fixed EFI partition. Existing Windows and GRUB entries retain their order.

### On the desktop

Open **Start → Store**. Install and open Elapsed, then launch a second timer from Start. Install **Counter**, choose **Edit** and press **F5** in Notepad. The program sums 1 through 10 and returns 55. Change 10 to 20 and run it again for 210.

Press **F3**, enter `app c` and choose **Run → Run x86-64** in Notepad. Space pauses the **Ten ticks** demo and Enter restarts it. Press Esc to return to your code. Choose **Run → Build .nx64...** to save the program and launch it from Files. Local x86-64 programs run at CPL0 as trusted kernel code, so use trusted code only. See the [C window API](source/native/dev/README.md#a-window-in-c) and [application runtime](source/native/apps/x64/README.md).

Press **F3** and enter `driver check` to compile and test the bundled read-only PCI drivers. Open `driver example pci` in Console to edit a [local C driver](source/native/drivers/modules/README.md) in Notepad. Installed drivers run in ring 0 with kernel privilege, so use trusted code. Use `dma` to see the active core DMA channels. The EDU example takes over its QEMU EDU BAR directly.

[TinyCC](source/native/dev/tiny/README.md) comes preinstalled. In **Store**, select TinyCC and press **Delete** to remove it or **I** to reinstall offline. F5 still runs the C subset without TinyCC.

With wired Ethernet online, press **U** inside Store to [download and verify](source/native/network/https/README.md) the [signed catalogue from terrafirma2026/nativeos](https://github.com/terrafirma2026/nativeos/blob/main/docs/catalog/native.cat). The bundled [Store](source/native/packages/README.md) includes Elapsed, Counter, a Dell ALC255 profile and an HDA preview filter. The audio extension only activates on matching hardware. Development builds are experimental and unsigned by default. Try them in a disposable VM first.

## Build and test

On x86-64 Linux or WSL, install GNU-EFI, GCC, binutils, Clang with RV64 support, LLD, LLVM, make, Rust, Cargo, Python 3, cryptography, CA certificates and file. The [setup guide](GUIDE.md) lists the ISO dependencies. Run from the repository root.

```sh
bash source/native/check.sh
export NATIVE_DEBUG_ROOT="$HOME/.cache/nativeos/alpine"
# First build only. Use an empty directory on a Linux filesystem.
sudo bash source/native/media/debug/deps.sh "$NATIVE_DEBUG_ROOT"
bash source/native/build.sh
```

The portable build produces `source/native/build/portable/NativeOS.iso` without changing boot settings. The ISO can run Live, launch the Linux-hosted Debug VM or install NativeOS to NVMe or SATA. See the [setup guide](GUIDE.md) for virtual machine tests, updates and recovery.
