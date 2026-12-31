# Universal Live and Install ISO

One Limine menu supports BIOS, IA32 UEFI and x64 UEFI. Use the arrow keys
and Enter. **NativeOS Live** starts after five seconds. A 64-bit CPU runs
the x86-64 desktop even with 32-bit firmware. Secure Boot must be off.

| Firmware | CPU | Live | Install | Debug |
| --- | --- | --- | --- | --- |
| BIOS | i686 or x86-64 | Yes | Blank disk | No |
| IA32 UEFI | i686 or x86-64 | Yes | Blank disk | No |
| x64 UEFI | x86-64 | Yes | [Install and maintenance](../../media/partition/README.md) | Yes |

## Installing on BIOS or IA32 UEFI

**Back up first. Use a dedicated, fully zeroed disk.** The installer runs
in RAM and checks the entire target before committing a new GPT. A disk
with no visible partitions can still contain data and be refused.

1. Choose **Install NativeOS**. Select a fixed, firmware-bootable SATA
   AHCI or NVMe disk. BIOS requires 512-byte logical sectors.
2. Select the available space and choose the size in MiB. The FAT32 volume
   holds both the system and the persistent workspace. Unused space stays free.
3. Check the device, size and sector range before typing **INSTALL**.
   BIOS installs Limine in the MBR and a small GPT BIOS boot partition.
   IA32 UEFI uses `EFI/BOOT/BOOTIA32.EFI` and offers to append a boot entry.
4. Remove the ISO and restart from the installed disk. Linux runs only
   during installation. Native uses its own drivers after handoff.

Keep the disk on its original port. Native binds the controller and port or
namespace and checks both GPT copies, partition GUID, range and FAT serial
before mounting. A changed controller or disk can prevent startup.
There is no partition resizing, in-place update or rollback on these two paths.

## Hardware and input

Limine ends boot services and hands Native a Multiboot2 memory map, ACPI
tables, a 32-bit RGB framebuffer below 4 GiB and the Live assets. The desktop
uses the supplied framebuffer dimensions at 100%. The Live FAT16 workspace
occupies 32 MiB of RAM and clears at shutdown.

Both builds share PCI discovery, xHCI rings, hub enumeration, HID descriptors,
boot keyboard and mouse protocols, device events and the PS/2 decoder.
USB and PS/2 can coexist. Each device feeds the desktop independently.
The driver uses USB interrupts for input. PS/2 uses the PIC on i686 and
MADT routes through the I/O APIC on x64. USB works without an i8042.
Only xHCI is implemented for USB. EHCI, OHCI and UHCI require other drivers.

### Shared drivers

Both targets compile the same storage, xHCI, audio and network controllers.
[Driver binding](../../drivers/bind.h) handles probe, attachment and shutdown.
[The build](../../drivers/build.sh) compiles separate object files for each CPU.
Device Manager reads the same binding state on both.

| Subsystem | Shared support |
| --- | --- |
| Storage | AHCI and NVMe boot volumes, USB mass storage with FAT, exFAT or NTFS |
| Audio | Intel HDA and compatible USB audio devices |
| Wired | RTL8168H and modern VirtIO net, DHCP, ARP and ICMP |
| Wireless | Intel 8265 and supported QuZ variants, with matching firmware and CPU entropy support |

The i686 desktop runs on the boot CPU with a TSC, PIT and PIC. PCI drivers
need ACPI, a local APIC, addressable BARs below 4 GiB and direct DMA. xHCI
needs MSI or MSI-X. Devices requiring write-back DMA also need a usable
MTRR map. i686 skips PCI DMA when firmware advertises DMAR or IVRS.
SSH, SFTP, TinyCC and loadable x64 drivers still require the x86-64 desktop.

QEMU exercises VirtIO DHCP, USB input, FAT and NTFS mounts and USB audio
registration on both targets. Physical NICs, Wi-Fi association and sound
playback require hardware testing.

## Reproduce

Prepare the standard [ISO build environment](../../../../GUIDE.md#build-the-portable-iso)
and Linux host root. Install GCC multilib including the 32-bit development
headers and libgcc. Install the Rust target for the shared radio library with
`rustup target add i586-unknown-linux-gnu` or provide equivalent target libraries.
This target keeps SSE2 optional. Extract the [Limine 12.12.0 binary distribution](https://github.com/Limine-Bootloader/Limine/releases/tag/v12.12.0)
to a Linux directory and build its host tool with make. Use a Linux host with
IA32 execution support. As root, prepare a separate x86 builder once in an
empty directory on the Linux filesystem. From source/native run

~~~sh
export NATIVE_INSTALL32_ROOT="$HOME/.cache/nativeos/installer-x86"
mkdir -p "$NATIVE_INSTALL32_ROOT"
(
    set -eu
    cd "$NATIVE_INSTALL32_ROOT"
    test -z "$(ls -A)"
    curl -fLSs https://dl-cdn.alpinelinux.org/alpine/v3.23/releases/x86/alpine-minirootfs-3.23.8-x86.tar.gz -o base.tgz
    tar xf base.tgz
    cp /etc/resolv.conf etc/
    chroot . /sbin/apk add --no-scripts --no-progress python3 dosfstools lsblk blkid sfdisk sgdisk kmod eudev linux-lts gcc musl-dev linux-headers
)
LIMINE_DIR=/absolute/path/to/limine bash build.sh --universal
python3 media/check-universal.py build/universal/NativeOS.iso
~~~

The tests require QEMU x86 system emulation, Pillow, dosfstools, mtools, ntfs-3g and OVMF for each
firmware width. Set OVMF32 and OVMF to the prefixes preceding
_CODE_4M.fd and _VARS_4M.fd if they differ from the defaults in /usr/share/OVMF.
Live tests use read-only boot media. Device tests attach disposable USB images and an isolated QEMU network. Installer tests use disposable raw disks,
save a Notepad document, boot again without the ISO and edit the saved file.
Each guest gets a private variable store. Screenshots and logs go to
build/universal/test. No physical disk is attached.
