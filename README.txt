OptiPlex Lab 08 for the Dell OptiPlex 3050
==========================================

Menu 08 starts Native 07 or Windows from the internal NVMe drive.
The two version numbers are intentional. Native 07 contains the tested
driver for this machine's Realtek RTL8168H (PCI 10ec:8168, XID 541).
No BIOS flash is involved. The lab EFI applications are unsigned.

Booting
-------
Leave the menu alone for the two-second introduction and three-second
countdown to start Bare Metal. Space pauses the countdown. Up or Down
changes the selection, Enter starts it, and Esc returns to firmware.
To get back from Bare Metal, power-cycle the Dell and select Windows.

Menu.efi loads Motion.bin from \EFI\OptiPlexLab on the EFI system
partition. Keep those two files together with Native.efi. The 300-frame
animation uses a 256-color palette and changes only the necessary spans
of pixels. The opening lines are a little thinner than in Menu 07.
The 1280 x 720 animation is centered on the firmware display.
This build requires a compatible aligned BGR framebuffer. If the video
mode or animation file is unavailable, the menu starts Windows.
There is no live rendering mode.

Recovery
--------
Use F12 at power-on and select Windows NVMe to bypass the menu.
The existing Ventoy recovery entry Dell3050-Recovery.efi also starts
Windows. From Windows, run recovery\Windows-First.cmd as administrator
on this Dell to put Windows NVMe first while retaining the lab entry.
The previous menu is saved on this machine in
C:\ProgramData\OptiPlexLab-01\Menu-07.efi and \EFI\OptiPlexLab\Menu07.bak
on the EFI system partition. These copies are for manual recovery.

Ethernet
--------
After ExitBootServices the bare-metal application runs on one CPU core.
It drives the NIC directly, obtains an IPv4 lease via DHCP and responds
to ARP and ICMP echo. The address can change. There is no command server
or SSH service while in Bare Metal. Use this build on the trusted lab LAN.
For the first 120 seconds it sends diagnostic counters including menu
timing to the workstation MAC F4:E9:D4:C1:F8:E0 (EtherType 0x88B5).

Dell hardware test
------------------
The menu recorded 59.9 FPS over 300 frames on a 1920 x 1080 output.
Mean frame update time was 7.39 ms. The slowest took 9.14 ms. No frame
update exceeded 16.67 ms. Timing measures the application writing to the
framebuffer. Monitor refresh synchronization was not measured.
Automatic boot reached Bare Metal. DHCP acknowledged 192.168.1.223.
The workstation verified 1,024 replies to 1,024 pings using 32, 128,
513 and 1,472 byte payloads. The NIC reported zero bad receives, overruns
and ring errors. The Windows menu handoff was checked in OVMF with a test
loader. This Dell test used the automatic Bare Metal selection.

Rebuilding
----------
Use x86-64 Linux with GNU-EFI, GCC, G++, binutils, file and the sanitizer
runtimes. From the corresponding source subdirectory run these commands.

menu       bash make.sh && bash build.sh
native     bash build.sh && bash check.sh
recovery   bash build.sh

Each build writes into its own build directory. SHA256SUMS covers the
shipped binaries and recovery script. Rebuilding does not install them.

