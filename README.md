# OptiPlex Lab

A dual-boot menu for the Dell OptiPlex 3050. Choose Windows or run a small, single-processor Ethernet and display application after `ExitBootServices`.

[Download the tested release](https://github.com/terrafirma2021/optiplex-lab/releases/tag/v11.1) · [Previous release without the NVMe probe](https://github.com/terrafirma2021/optiplex-lab/releases/tag/v09)

## Connect from the X570

Boot **Bare Metal** and wait for **SSH 2222** on the Dell. On the paired Windows workstation, open [OptiPlex-SSH.cmd](client/OptiPlex-SSH.cmd). The launcher runs OpenSSH with the dedicated client identity and a pinned host key. It also accepts commands piped from PowerShell.

```powershell
@("status", "net", "exit") | .\client\OptiPlex-SSH.cmd
```

| Command | Result |
| --- | --- |
| `status` | Build, initial APIC ID, uptime, framebuffer resolution and current lease |
| `net` | Link speed, DHCP, RX/TX counts, errors and ping replies |
| `nvme` | PCI device, namespace, capacity, sector size and boot read count |
| `fs` | Workspace status and read-only checks of the boot files |
| `ls [dir]` | List workspace entries |
| `cat file` | Preview up to 4096 bytes of text |
| `write file text` or `save file text` | Create or replace a text file. Use names without spaces for these commands |
| `reboot` | Restart the Dell via the platform ACPI reset mechanism |
| `identify` | Draw an identification banner on the Dell |
| `clear` | Remove the banner |
| `help` | Show the available commands |
| `exit` | End this SSH session and keep Bare Metal running |

One connection at a time. SSH supports single commands and a prompt without a PTY (`-T`). Close SSH with `exit` before starting SFTP. Commands are limited to the table above. There is no OS shell, port forwarding, raw disk access or executable loader.

## Persistent workspace

Open [OptiPlex-SFTP.cmd](client/OptiPlex-SFTP.cmd) on the paired workstation. The virtual root `/` maps to `L:\workspace` in Windows on this Dell. Use `projects`, `data`, `logs` and `tests` or create other folders. For example, from a local folder containing `demo.bin`, run the following commands in SFTP.

```text
put demo.bin projects/demo.bin
ls projects
get projects/demo.bin copy.bin
bye
```

SFTP v3 supports directory listings, reads and writes, mkdir, rename, remove and rmdir. Use absolute paths from `/` to navigate. Parent segments and drive letters are rejected. Use ASCII names with letters, numbers, spaces and `._-+@()`. The console accepts 512 bytes per line. SFTP allows one open file and one directory per connection, sequential uploads and packets up to 128 KiB. FAT32 limits each file to 4 GiB minus one byte. Timestamps are fixed. Files are unencrypted on disk. Uploads write directly, so an interrupted overwrite can leave a partial file. Use a new name, close, download and verify important transfers before deleting old copies.

Native 11.1 runs polled NVMe I/O on the boot CPU after `ExitBootServices`. It checks the expected Dell controller and boot volume, primary and backup GPT tables, partition 4 GUID, bounds and FAT32 geometry. The block driver only accepts writes inside the pinned 20 GiB LABDATA partition. The ESP reader checks specific boot assets and exposes only metadata. No SFTP upload changes Native or starts automatically. Install a verified Native build separately from Windows and preserve the keys and menu.

The filesystem uses [FatFs R0.16](https://elm-chan.org/fsw/ff/00index_e.html) with a single volume, ASCII conversion and synchronous NVMe writes. The vendored zssh 0.5.0 adds the authenticated SFTP subsystem request. See the [SFTP v3 draft](https://datatracker.ietf.org/doc/html/draft-ietf-secsh-filexfer-02) and [ACPI reset mechanism](https://uefi.org/htmlspecs/ACPI_Spec_6_4_html/04_ACPI_Hardware_Specification/ACPI_Hardware_Specification.html).

## Boot and recovery

- [Menu 08](source/menu) plays a two-second introduction followed by a three-second countdown. Bare Metal is the automatic selection. Space pauses, Up or Down changes selection, Enter starts it and Esc returns to firmware.
- The menu loads `Motion.bin` from `\EFI\OptiPlexLab` on the NVMe EFI system partition. The 1280 × 720 animation is centered on the display. The 256-color frames update only changed parts of the framebuffer. An unsupported video mode or unavailable animation starts Windows.
- [Native 11.1](source/native) saves the framebuffer address before leaving UEFI boot services. The boot processor writes text pixels and polls the Realtek RTL8168H. The application starts no additional CPUs. It has no Intel graphics modesetting driver.
- F12 → **Windows NVMe** bypasses the menu. The existing Ventoy [recovery app](source/recovery) can also start Windows. Run [Windows-First.cmd](recovery/Windows-First.cmd) as administrator on the original Dell to put Windows first. The previous native binary is saved locally as `N10.bak` on the EFI partition and `C:\ProgramData\OptiPlexLab-01\Native11\Native10.efi` in Windows.

## Networking and key handling

The C driver handles DHCP, ARP, ICMP and the Ethernet frames for TCP. The Rust [console](source/native/console) uses [smoltcp](https://github.com/smoltcp-rs/smoltcp) and [zssh](https://github.com/TomCrypto/zssh) without an OS runtime. The server accepts one Ed25519 client identity for `lab` on TCP 2222. It only processes TCP frames from the configured workstation MAC on this /24 LAN. Key authentication is required even for that MAC.

- The workstation stores `lab_ed25519` and `known_hosts` under `%LOCALAPPDATA%\OptiPlexLab`. The launcher expects `192.168.1.223`. If DHCP changes, verify the new address on screen and update both the launcher and the pinned host entry.
- On the Dell, `\EFI\OptiPlexLab\Console.key` is a separate 64-byte file containing the Dell's 32-byte Ed25519 host seed followed by the workstation's 32-byte public key. The EFI partition is unencrypted. Protect physical and administrator access to the drive. Never upload the key file. The release excludes keys and does not automatically pair a new machine. Preserve this file on updates.
- Missing credentials, missing stack space or unavailable RDSEED leave SSH disabled. SSH setup has a 20-second deadline. TCP idle timeout is five minutes. The session ends after 15 minutes or on link loss or DHCP refresh. Reconnect if needed.
- For the first 120 seconds, Native sends local diagnostic counters to the X570 using EtherType 0x88B5. They include menu frame timing. This is experimental lab software for the trusted LAN. Keep port 2222 off the public internet. The embedded SSH library uses classical key exchange.

## Hardware verification

| Dell 3050 check | Result |
| --- | --- |
| Menu 08 | 59.9 FPS over 300 frames at 1920 × 1080 output. Framebuffer update mean 7.39 ms, maximum 9.14 ms. Monitor synchronization was not measured. |
| Native 11.1 | Boot processor initial APIC ID 0, framebuffer 1920 × 1080, 1 Gbps, DHCP 192.168.1.223 |
| Native 11.1 persistence | SSH reboot returned to Native with fresh uptime. SFTP downloads of two 198,113-byte copies matched the source SHA-256. |
| Native 09 SSH regression baseline | Pinned OpenSSH login, interactive commands, display banner on/off and reconnects succeeded. A keyless login was denied. |
| Native 09 concurrent ICMP baseline | First run verified 1,023/1,024 while the Dell counted 1,024 sent. Second run verified 1,024/1,024 during 18 SSH reconnects. Zero reported RX errors or overruns. |

The isolated Linux test additionally checked a wrong key, wrong user and unknown command. The Windows menu handoff was exercised with a stand-in loader in OVMF.

## Build and test

Use x86-64 Linux with GNU-EFI, GCC, G++, binutils, file, AddressSanitizer, UBSan, Rust and Cargo. The tested Rust version was 1.93.1. Set `EFI_PREFIX` when GNU-EFI is installed outside `/usr`. The first native build downloads the locked Rust dependencies.

```sh
bash source/menu/make.sh
bash source/menu/build.sh
bash source/native/build.sh
bash source/native/check.sh
bash source/recovery/build.sh
```

To exercise the freestanding TCP and SSH library with temporary keys in an isolated network namespace, use a Linux environment with TUN, iproute2, OpenSSH, Python 3 and permission to create network namespaces.

```sh
unshare -n bash source/native/console/check.sh
```

After building the menu and Native, run the storage test with QEMU x86-64, OVMF, Python 3, gdisk, mtools and dosfstools. It uses an isolated temporary disk image and substitutes QEMU's controller identity only in the disposable test build. The VM disk is read-only. The result must match the host CRC32. Set `OVMF_CODE`, `OVMF_VARS` and `QEMU_DATA` to override the standard Linux paths.

```sh
bash source/native/check-storage.sh
```

Builds write into each component's build directory and leave installed files alone. For the tested unsigned EFI binaries, download **OptiPlex-Lab-11.1.zip** from Releases and run `sha256sum -c SHA256SUMS` inside the extracted folder. The generated GitHub source archives omit binaries and animation data.
