# NativeOS for x86-64 UEFI

Run Live starts automatically after eight seconds. Enter starts immediately.
The desktop, files, settings and optional apps use a 32 MiB RAM volume.
Changes disappear at power off. Live mode has no SSH keys or writable
internal drive. USB data media mount read-only. Use an xHCI keyboard and
a firmware graphics framebuffer. Networking is optional.

Open Start and choose Store. Press I to install the selected app. Press
Enter to open it. Counter opens a copy in Notepad. F5 runs its C subset.
Run > Run with TinyCC compiles the current document in an isolated RV64
guest. Temporary memory is released on return. In Console, "app example"
launches a countdown. "app edit" opens the source in Notepad.
The bundled catalogue works offline with the clock set between January
2026 and December 2028. A live session loses all files on shutdown.

Inside Store press U to download the signed catalogue directly over Ethernet.
This requires a supported NIC, DHCP with DNS, a valid clock and RDSEED.
Choose Install or Update after the catalogue is checked. The ALC255 profile
is data for the built-in driver and only applies to matching audio hardware.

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

This is an experimental, unsigned development image. Use a disposable
virtual machine first. It does not include Windows or the Dell dual-boot
menu. Supported hardware is limited to the drivers included in the image.
No physical installation is performed by the build or test scripts.
Keep a separate backup before trying the installer on physical hardware.
The ISO contains no console credentials. Installed SSH is disabled until
a unique EFI/NativeOS/Console.key is provisioned separately.

The optical filesystem includes TinyCC-source.tar.gz and licenses for
TinyCC and BearSSL. For the complete source and rebuild instructions see
https://github.com/terrafirma2026/nativeos and the matching source ZIP.
