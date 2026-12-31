# Raspberry Pi 4 Model B

Experimental ARM64 port. The ISO uses U-Boot for mode selection. On installed drives the firmware loads kernel8.img directly. The same C desktop, window manager, renderer, Files, Notepad, Task Manager and FAT workspace used on PCs run directly at EL1. The PC and Pi 4 payloads ship together in NativeOS.iso.

QEMU boots the desktop with an emulated framebuffer, serial input, a direct DWC2 keyboard or mouse and a writable SD workspace. The AVS thermal sensor uses calibration from the board device tree. The GENET driver shares the NativeOS DHCP, ARP and ICMP code. Hardware testing is pending.

## Use the universal ISO

| Mode | What starts |
| --- | --- |
| Live | ARM64 NativeOS with a temporary RAM workspace after five seconds. |
| Debug | Temporary ARM64 Linux host with NativeOS in an isolated QEMU Pi 4 guest. |
| Install | The same Linux installer console as on PCs with microSD and USB destinations. |

Use the arrow keys and Enter. **Install erases the entire selected drive.** Back it up first. Press **d**, choose the destination by number and press **f**. Enter the workspace size in MiB or press **a** for all available space. Check the drive name, size and transport before typing **ERASE**. Remove the Live drive before restarting. The installed desktop runs directly on the Pi. USB boot requires a [Pi EEPROM boot order](https://www.raspberrypi.com/documentation/computers/raspberry-pi.html#usb-mass-storage-boot) that includes USB.

The Pi layout requires at least 256 MiB and 512-byte logical sectors. It reserves 1 MiB for alignment and 64 MiB for boot. The FAT32 workspace uses the remaining capacity by default. A custom size of at least 128 MiB leaves the rest unallocated. The PC resize, dual-boot, update and rollback tools do not apply to Pi drives. USB persistence requires a writable xHCI mass-storage device supporting bulk-only transport and READ(10), below 2 TiB. USB installations match a per-installation identifier. Removing the workspace disconnects it until restart.

Pi boot files share the FAT partition used for PC UEFI boot. Board testing requires writing the whole ISO as a raw image to a spare card, which erases its contents. Copying the ISO file onto a filesystem cannot boot the Pi. Physical firmware boot is unconfirmed.

With the ISO mounted at /mnt/native on Linux, run either command from a writable directory containing NativeOS.iso.

    python3 /mnt/native/pi4/pi4.py NativeOS.iso
    bash /mnt/native/pi4/media.sh NativeOS.iso NEW-CARD.img

The first runs the ARM64 desktop in QEMU with a keyboard and serial console. It needs Python 3, mtools, device-tree-compiler and QEMU with raspi4b support. The second creates a persistent microSD image from the same build. It needs Bash, xorriso, mtools, dosfstools and sfdisk. It refuses existing output paths. Neither tool writes physical disks.

## Board bring-up

The primary core handles GIC interrupts, one-shot timer wakeups and desktop events. The other cores are parked. The desktop uses the firmware framebuffer and reports the image and stack reservation within the first 64 MiB. The clock shows uptime unless an external real-time clock supplies the time. The SD driver parks the requesting I/O task while the card is busy. The main loop continues handling Ethernet, USB and one-shot timers. Only enabled, compatible SD controllers can supply a workspace.

For initial input, use a PL011 serial terminal at 115200 8N1 with software flow control off. The Pi 4 configuration uses the disable-bt overlay. Ctrl+A through Ctrl+H send F1 through F8. Ctrl+G opens Notepad. Type text, then Ctrl+S and Enter to save.

Device Manager lists PCIe functions behind an active root port. A single idle xHCI endpoint with a free BAR on the Pi 4 direct DMA window can use the shared NativeOS driver. It uses INTx, an uncached page pool and the same I/O tasks and USB stack as the PC port. DWC2 separately accepts one boot-protocol HID device on an enabled OTG host.

The Pi 4 USB-A ports depend on the physical VL805 controller. The bridge can reclaim an already assigned BAR only after the controller has halted. PCIe link training and firmware still need board tests. Keep serial available for the first boot. The shared xHCI audio driver supports compatible 48 kHz USB devices. Open Settings, choose Sound and press Space to preview the selected output. Settings last for the session. Playback has been exercised in QEMU. Input and physical USB audio still need hardware tests.

Wireless networking, SSH, onboard audio, Bluetooth, GPU acceleration, ARM64 app packages and PC partition editing remain unavailable.

## Board and header drivers

NativeOS reads the BCM2711 GPIO controller and the ACT LED polarity from the device tree. The LED indicates persistent workspace transfers. GENET mixes an available RNG200 word into each new DHCP transaction ID. A fault or empty FIFO leaves the time-based ID in place.

External devices require an enabled controller, a matching pin group and an enabled child in the device tree. NativeOS leaves the standard header buses alone by default.

| Controller | Supported device | Operation |
| --- | --- | --- |
| I²C1, GPIO 2–3 | DS1307 or DS1338 at `0x68` | Read the clock once at startup. The ARM timer advances it. Invalid time or a halted oscillator leaves uptime on screen. |
| SPI0, GPIO 8–11 | `jedec,spi-nor` on active-low CE0, mode 0 | Read the JEDEC ID for Device Manager. No filesystem or flash writes. |

Both transfers use interrupts and a shared 100 ms deadline. A missing peripheral does not block desktop startup. The extended QEMU tests attach an emulated DS1338 and M25P80 and repeat the boot with both devices absent. Physical pins and LED behavior still need a board test.

## Build and test

Run from source/native on Linux. Use Bash, Clang, LLD, llvm-objcopy, ARM64 libc headers, curl, tar, dosfstools, sfdisk and mtools. The tests also use a host C compiler, libfdt-dev, fdtput, Python 3 with Pillow and QEMU with the raspi4b machine.

    bash boot/pi/deps.sh
    bash boot/pi/build.sh
    bash boot/pi/media.sh
    bash boot/pi/test.sh

After a full build, test the embedded Live payload with the same VM harness.

    bash boot/pi/test.sh build/NativeOS.iso

To exercise the U-Boot handoff with PCIe-capable QEMU, run these separately.

    python3 -B boot/pi/menu_test.py build/NativeOS.iso live
    python3 -B boot/pi/menu_test.py build/NativeOS.iso install
    python3 -B boot/pi/menu_test.py build/NativeOS.iso debug
    python3 -B boot/pi/menu_test.py build/NativeOS.iso install-sd

Set PI_TEST_EXTENDED=1 with QEMU 11.2 and libslirp to exercise isolated DHCP and link changes, the thermal sensor, a PCIe xHCI keyboard and mouse, keyboard hot-plug, 48 kHz USB playback and a read-only USB FAT volume. Both installer tests boot a copy of the destination without the Live medium, save a file and read it back from the workspace. The default tests also run on QEMU 10.2 without GENET.

DTC_DIR and PI_FIRMWARE select prepared source and firmware directories. ARM_HEADERS selects the ARM64 include directory. The dependency script uses a per-user cache and leaves existing directories alone.

The universal ISO assembles the Pi boot files once. Debug boots the same kernel that Install copies to the destination. Install creates the boot and workspace filesystems directly on the selected drive.

The standalone `media.sh` test builder produces build/pi/NativeOS-Pi4.img, a 256 MiB raw card image. It contains a 64 MiB firmware partition and a 128 MiB workspace. Only the second partition of a card with the NativeOS marker, matching geometry and FAT32 label is eligible for workspace writes. An absent or unrecognised card uses temporary RAM. The scripts work on image files only.

The quick test loads the ARM image directly. The menu test loads U-Boot from the ISO and selects a mode. Both bypass the physical Pi EEPROM and VideoCore boot process. The test adjusts a temporary device tree for QEMU's SD wiring and OTG controller. It exercises input and saves a document on a disposable copy of the image. Physical SD routing and HDMI output still require board tests.
