# OptiPlex Lab

A dual-boot menu for the Dell OptiPlex 3050. Choose Windows or run a small, single-processor Ethernet and display application after `ExitBootServices`.

[Download the tested release](https://github.com/terrafirma2021/optiplex-lab/releases/tag/v10) · [Previous release without the NVMe probe](https://github.com/terrafirma2021/optiplex-lab/releases/tag/v09)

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
| `fs` | Boot partition, FAT32 geometry, file sizes and Native CRC32 |
| `identify` | Draw an identification banner on the Dell |
| `clear` | Remove the banner |
| `help` | Show the available commands |
| `exit` | End this SSH session and keep Bare Metal running |

One connection at a time. Use SSH without a PTY (`-T`). Both the interactive prompt and single commands work. The console only implements the commands above. It has no OS shell, file transfer, forwarding, memory access or code upload. Power-cycle the Dell to switch back to Windows.

## Read-only storage

Native 10 discovers the boot device through the loaded image path. The probe starts after `ExitBootServices` and uses its own polled NVMe queues on the Dell's WD_BLACK SN850X. It is restricted to the expected PCI identity, location, boot partition GUID and geometry on this Dell. It never scans other disks. The only NVM I/O operation it submits is Read.

The reader validates the primary GPT header, partition table CRCs and boot partition identity. It reads the FAT32 boot sector and follows directory and file cluster chains with bounds on work and time. It checks the Menu and Motion headers and calculates CRC32 over the full Native file. CRC32 is a readback check, not signature verification. The fixed SSH commands report cached boot results and cannot request paths, sectors, writes or executable uploads. The console key is still provisioned separately and read before the handoff.

The Dell check found namespace 1 at PCI 01:00.0 with 1,000,204,886,016 bytes and 512-byte sectors. GPT partition 1 held a 260 MiB FAT32 volume with 512-byte clusters. The driver completed 1,141 reads. Native.efi was 279,845 bytes with CRC32 `d0da06cf`. Rebuilds can differ from this release.

## Boot and recovery

- [Menu 08](source/menu) plays a two-second introduction followed by a three-second countdown. Bare Metal is the automatic selection. Space pauses, Up or Down changes selection, Enter starts it and Esc returns to firmware.
- The menu loads `Motion.bin` from `\EFI\OptiPlexLab` on the NVMe EFI system partition. The 1280 × 720 animation is centered on the display. The 256-color frames update only changed parts of the framebuffer. An unsupported video mode or unavailable animation starts Windows.
- [Native 10](source/native) saves the framebuffer address before leaving UEFI boot services. The boot processor writes text pixels and polls the Realtek RTL8168H. The application starts no additional CPUs. It has no Intel graphics modesetting driver.
- F12 → **Windows NVMe** bypasses the menu. The existing Ventoy [recovery app](source/recovery) can also start Windows. Run [Windows-First.cmd](recovery/Windows-First.cmd) as administrator on the original Dell to put Windows first. The previous native binary is saved locally as `Native09.bak` on the EFI partition and `C:\ProgramData\OptiPlexLab-01\Native10\Native09.efi` in Windows.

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
| Native 10 | Boot processor initial APIC ID 0, framebuffer 1920 × 1080, 1 Gbps, DHCP 192.168.1.223 |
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

Builds write into each component's build directory and leave installed files alone. For the tested unsigned EFI binaries, download **OptiPlex-Lab-10.zip** from Releases and run `sha256sum -c SHA256SUMS` inside the extracted folder. The generated GitHub source archives omit binaries and animation data.
