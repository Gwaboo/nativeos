# NativeOS for x86-64 UEFI

Run Live starts automatically after eight seconds. Enter starts immediately.
The desktop, files, settings and optional apps use a 32 MiB RAM volume.
Changes disappear at power off. Live mode has no SSH keys or writable
internal drive. USB data media mount read-only. Use an xHCI keyboard and
a firmware graphics framebuffer. Networking is optional.

Open Start and choose Store. Press I to install the selected app. Press
Enter to open it. Counter opens a copy in Notepad. F5 runs its C subset.
Run > Run with TinyCC compiles and executes the current document in a
bounded RV64 guest. Run > Run x86-64 compiles locally and executes the
result on the processor in user mode. Use trusted examples on this
experimental build. Press F3, type "app c" and press Enter to open the C
window demo. In Notepad choose Run > Run x86-64. Press Space to pause
or resume, Enter to restart and Esc to close. Run > Build .nx64... saves
a new executable. Launch it in Files by selecting Open and confirming Run.
In Console, "app example" launches the interpreted countdown and "app edit"
opens its source in Notepad.

Press F3 and enter "driver check" to compile the three bundled readers,
test each available controller and release the temporary bindings.
Enter "driver example pci" to open the SMBus reader in Notepad.
Choose Run > Build .nx64... and save as /workspace/pci.nx64. Return to
Console and enter "driver load /workspace/pci.nx64". Use "driver list",
then "driver unload 1" with the actual slot number. Use trusted code only.
Local bindings last until unload or shutdown.

The EDU driver requires a QEMU Q35 virtual machine with the following
options for isolated DMA. Use "dma" to inspect the current state.
-machine q35 -device intel-iommu,intremap=off,caching-mode=off -device edu

The bundled catalogue works offline with the clock set between January
2026 and December 2028. A live session loses all files on shutdown.

Inside Store press U to download the signed catalogue directly over Ethernet.
This requires a supported NIC, DHCP with DNS, a valid clock and RDSEED.
Choose Install or Update after the catalogue is checked. Hardware packages
are applied only when the local device matches.

For a separate firmware check, press U in the boot menu. On the installed
image, U must be pending at startup. This requests the app catalogue from
terrafirma2026.github.io using the first firmware HTTP service. It needs
working IPv4 settings, DNS, HTTPS and firmware trust. Failure leaves
the offline catalogue available. The desktop validates the signed bundle
before accepting it. This does not update the operating system.

Press I at the boot menu to see eligible install targets. Use a separate empty FAT32 EFI
System Partition labelled NATIVEOS on a GPT NVMe drive with 512-byte
sectors, at least 64 MiB. Use a conventional 128-entry GPT and two FATs.
Do not relabel a Windows partition. Native does not format, resize or
delete partitions. Select the listed target and check the PCI location,
namespace, partition and GUID. Type INSTALL only to approve that target.
Any different key cancels. If interrupted, inspect the partition before
retrying. There is no automatic deletion of incomplete files.

After verification, remove the boot media and select the NVMe UEFI boot
option. Firmware must support the default EFI/BOOT/BOOTX64.EFI path on
that drive. This installer does not change BootOrder. The installed
workspace lives in /workspace on the selected dedicated partition. It
is bound to the partition GUID, namespace, geometry and FAT serial.

## Offline system updates

Use trusted release media. Confirm the ISO checksum through an independent
trusted channel before booting it. The firmware sees an unsigned EFI
application. A detached Ed25519 signature on the OS update is checked
separately, once that application is running.

For installations created with 21.2 or later, boot a newer signed release
and press A. Pick the installation by number. Confirm the partition GUID
and the old and new generations. Type UPDATE to apply it. Development
images have generation zero. Unsigned media cannot supply an update.
Remove the media and boot the NVMe drive after verification. The updater
preserves the original EFI boot file, workspace, settings and app packages.
Use the Store separately to update installed apps.

If the new desktop will not start, boot trusted recovery media and press R.
Choose the installation and type ROLLBACK. This withdraws the latest update
and selects the preceding valid release or the original installation.
Boot errors after firmware handoff require this manual recovery step.
Keep a backup. A damaged FAT filesystem may need separate repair.
The original Dell dual-boot layout and 21.0 or 21.1 installations lack
this recovery loader and are ineligible. Never copy marker files by hand.
For release signing and verification see [Preparing a system release](updates.md).

This is an experimental development image. Use a disposable
virtual machine first. It does not include Windows or the Dell dual-boot
menu. Supported hardware is limited to the drivers included in the image.
No physical installation is performed by the build or test scripts.
Keep a separate backup before trying the installer on physical hardware.
The ISO contains no console credentials. Installed SSH is disabled until
a unique EFI/NativeOS/Console.key is provisioned separately.

The optical filesystem includes TinyCC-source.tar.gz and licenses for
TinyCC and BearSSL. For the complete source and rebuild instructions see
https://github.com/terrafirma2026/nativeos and the matching source ZIP.
