# Raspberry Pi 4 Model B

Experimental ARM64 port. The Pi firmware loads kernel8.img and hands the device tree to NativeOS. The same C desktop, window manager, renderer, Files, Notepad, Task Manager and FAT workspace used on PCs run directly at EL1. The PC and Pi 4 payloads ship together in NativeOS.iso.

QEMU boots the desktop with an emulated framebuffer, serial input, a direct DWC2 keyboard or mouse and a writable SD workspace. The AVS thermal sensor uses calibration from the board device tree. The GENET driver shares the NativeOS DHCP, ARP and ICMP code. Hardware testing is pending.

## Use the universal ISO

**Live** starts directly with a temporary RAM workspace. Pi boot files share the FAT partition used for PC UEFI boot. Board testing requires writing the whole ISO as a raw image to a spare card, which erases its contents. Copying the ISO file onto a filesystem cannot boot the Pi. Physical firmware boot is unconfirmed.

With the ISO mounted at /mnt/native on Linux, run either command from a writable directory containing NativeOS.iso.

    python3 /mnt/native/pi4/pi4.py NativeOS.iso
    bash /mnt/native/pi4/media.sh NativeOS.iso NEW-CARD.img

The first runs the ARM64 desktop in QEMU with a keyboard and serial console. It needs Python 3, mtools, device-tree-compiler and QEMU with raspi4b support. The second creates a persistent microSD image from the same build. It needs Bash, xorriso, mtools, dosfstools and sfdisk. It refuses existing output paths. Neither tool writes physical disks. The Linux-hosted Debug and partition installer menus run on x86 PCs only.

## Board bring-up

The primary core handles GIC interrupts, one-shot timer wakeups and desktop events. The other cores are parked. The desktop uses the firmware framebuffer and reports the image and stack reservation within the first 64 MiB. The clock shows uptime. The SD path waits for interrupts during synchronous sector transfers.

For initial input, use a PL011 serial terminal at 115200 8N1 with software flow control off. The Pi 4 configuration uses the disable-bt overlay. Ctrl+A through Ctrl+H send F1 through F8. Ctrl+G opens Notepad. Type text, then Ctrl+S and Enter to save.

Device Manager lists PCIe functions behind an active root port. A single idle xHCI endpoint with a free BAR on the Pi 4 direct DMA window can use the shared NativeOS driver. It uses INTx, an uncached page pool and the same I/O tasks and USB stack as the PC port. DWC2 separately accepts one boot-protocol HID device on an enabled OTG host.

The Pi 4 USB-A ports depend on the physical VL805 controller. PCIe link training, controller firmware and preconfigured endpoints still need hardware work. Keep serial available for the first boot. Wireless networking, SSH, audio, Bluetooth, GPU acceleration, ARM64 app packages and the PC installer and Debug environment remain unavailable.

## Build and test

Run from source/native on Linux. Use Bash, Clang, LLD, llvm-objcopy, ARM64 libc headers, curl, tar, dosfstools, sfdisk and mtools. The tests also use a host C compiler, libfdt-dev, fdtput, Python 3 with Pillow and QEMU with the raspi4b machine.

    bash boot/pi/deps.sh
    bash boot/pi/build.sh
    bash boot/pi/media.sh
    bash boot/pi/test.sh

After a full build, test the embedded Live payload with the same VM harness.

    bash boot/pi/test.sh build/NativeOS.iso

Set PI_TEST_EXTENDED=1 with QEMU 11.2 and libslirp to exercise isolated DHCP and link changes, the thermal sensor, a PCIe xHCI keyboard and mouse, keyboard hot-plug and a read-only USB FAT volume. The default tests also run on QEMU 10.2 without GENET.

DTC_DIR and PI_FIRMWARE select prepared source and firmware directories. ARM_HEADERS selects the ARM64 include directory. The dependency script uses a per-user cache and leaves existing directories alone.

The build produces build/pi/NativeOS-Pi4.img, a 256 MiB raw card image. It contains a 64 MiB firmware partition and a 128 MiB workspace. Only the second partition of a card with the NativeOS marker, matching geometry and FAT32 label is eligible for workspace writes. An absent or unrecognised card uses temporary RAM. The scripts work on image files only.

QEMU loads the ARM image directly, bypassing Pi firmware. The test adjusts a temporary device tree for QEMU's SD wiring and OTG controller. It exercises input and saves a document on a disposable copy of the image. Physical SD routing and HDMI output still require board tests.
