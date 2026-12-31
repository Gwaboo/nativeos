# NativeOS

NativeOS is a bare-metal desktop for x86-64 PCs. UEFI loads NativeOS, which draws the boot menu. When you start Live or boot an installed copy, NativeOS reads the firmware memory map and calls `ExitBootServices()`. From that point on, its own code manages memory, handles interrupts, drives devices and draws the desktop directly into the framebuffer. No separate operating system or kernel runs underneath it.

**Debug** boots a temporary Linux host and runs the same NativeOS image in a virtual machine.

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

| Key | Action | What happens |
| --- | --- | --- |
| `l` | Run Live | Run directly on the hardware. The 32 MiB RAM workspace clears at shutdown. |
| `d` | [Debug](source/native/media/README.md#debug) | Start a temporary Linux host and run the same NativeOS desktop in QEMU with virtual devices. |
| `i` | Install | Choose a drive or prepared partition, apply an update or roll back. |
| `x` or Esc | Exit | Return to UEFI firmware. |
| `u` | Refresh catalogue | Check for an updated app catalogue through UEFI, then start Live. Offline, use the bundled copy. |

To install to a drive, press `i` then `d` and follow the [illustrated installation guide](https://terrafirma2026.github.io/nativeos/install.html).

### Install alongside an existing system

The [installer](source/native/media/README.md#install-to-a-drive) finds attached drives and detects the logical sector size automatically. Choose a blank disk or a gap on a GPT disk. NativeOS creates its own FAT32 EFI partition and shows you exactly which sectors it will use before writing.

**Choose where your files live.** NVMe and direct SATA AHCI installations keep the workspace on disk. On USB and other firmware-only drives, the boot files stay on the drive and the workspace clears at shutdown.

![NativeOS installation and maintenance menu](docs/assets/boot/maintenance.png)

| From Install | Action |
| --- | --- |
| `d` | Install on a drive or alongside an existing system. |
| `i` | Use a prepared, empty NativeOS EFI partition. |
| `p` | Resize an eligible FAT32 data partition or delete a partition. |
| `e` | Add a missing NativeOS entry to the UEFI boot menu. |
| `a` | Apply a signed update. |
| `r` | Roll back to the previous release. |
| `b` | Return to the start menu. |

**Back up your files and recovery keys before changing partitions.** The installer verifies the disk layout and files. Adding a UEFI boot entry requires separate confirmation.

**Sharing a drive with Windows?** Use [Shrink Volume in Windows Disk Management](https://learn.microsoft.com/en-us/windows-server/storage/disk-management/shrink-a-basic-volume) on the NTFS volume and leave the new space unallocated. Boot the ISO, press `i` then `d`, and select that gap. Leave the Windows EFI and recovery partitions in place.

The ISO includes an [offline resize helper](source/native/media/partition/README.md) for unencrypted NTFS and ext4 volumes. Run it from Ubuntu Live. Once it verifies the resize, restart directly into the NativeOS ISO and install in the new gap. For NTFS, [`ntfsresize`](https://manpages.ubuntu.com/manpages/tenacious/man8/ntfsresize.8.html) schedules a filesystem check. Let it finish the next time you boot Windows.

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
