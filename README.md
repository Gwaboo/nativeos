# OptiPlex Lab

A dual-boot menu for the Dell OptiPlex 3050. Choose Windows or run a small, single-processor Ethernet and display application after `ExitBootServices`.

[Download the tested release](https://github.com/terrafirma2021/optiplex-lab/releases/tag/v13.1) · [Previous release without the NVMe probe](https://github.com/terrafirma2021/optiplex-lab/releases/tag/v09)

## Connect from the X570

Boot **Bare Metal** and wait for **SSH 2222** on the Dell. On the paired Windows workstation, open [OptiPlex-SSH.cmd](client/OptiPlex-SSH.cmd). The launcher runs OpenSSH with the dedicated client identity and a pinned host key. It also accepts commands piped from PowerShell.

```powershell
@("status", "net", "exit") | .\client\OptiPlex-SSH.cmd
```

| Command | Result |
| --- | --- |
| `status` | Build, initial APIC ID, uptime, framebuffer resolution and current lease |
| `cpu` | Model, available cores, active boot processor, clock limits and measured frequency |
| `limits` | Live frequency limit reasons and separate latched history |
| `temp` | Boot core and package temperature, headroom to TjMax and current thermal status |
| `jitter` | Sample boot processor timing for 100 ms and count SMIs |
| `net` | Link speed, DHCP, RX/TX counts, errors and ping replies |
| `nvme` | PCI device, namespace, capacity, sector size and boot read count |
| `fs` | Workspace status and boot file metadata |
| `ls [dir]` | List workspace entries |
| `cat file` | Preview up to 4096 bytes of text |
| `write file text` or `save file text` | Create or replace a text file. Use names without spaces for these commands |
| `reboot` | Restart the Dell via the platform ACPI reset mechanism |
| `identify` | Draw an identification banner on the Dell |
| `clear` | Remove the banner |
| `help` | Show the available commands |
| `exit` | End this SSH session and keep Bare Metal running |

One connection at a time. SSH supports single commands and a prompt without a PTY (`-T`). Close SSH with `exit` before starting SFTP. Commands are limited to the table above. There is no OS shell, port forwarding, raw disk access or executable loader.

## CPU measurements

Run `cpu`, `temp` or `jitter` in the SSH prompt. The clock estimate uses the change in APERF and MPERF over a 10 ms active sample. The timestamp counter (TSC) is calibrated at boot. Native only reads model-specific registers on the matched Skylake processor with the relevant CPU features. Unsupported measurements and invalid temperature readings are reported as unavailable.

`jitter` records intervals between consecutive fenced timestamp reads on the boot processor. Each interval includes the cost of sampling and updating the histogram. Network polling pauses while the sample runs. The median and 99th percentile use one-tick bins up to 1023 ticks, with a final overflow bin. The maximum uses the full counter difference. Counts at 1, 10 and 100 microseconds are cumulative. The SMI count covers the whole sample and cannot identify the cause of any individual gap. The observed maximum is specific to that run and provides no timing guarantee.

`limits` polls the Skylake CPU 100 times over 10 ms. Each count reports how many samples had that reason active. External PROCHOT indicates that the platform requested a frequency reduction. The CPU cannot tell us which component requested it. PL1 and PL2 are power limits. VR refers to the voltage regulator. The sticky log can include earlier events and is never cleared by this command. The APERF/time estimate uses elapsed time from the calibrated TSC. See the [Intel Skylake limit reasons](https://www.intel.com/content/dam/develop/external/us/en/documents/335592-sdm-vol-4.pdf#page=288).

Register references include the [Intel processor manuals](https://www.intel.com/content/www/us/en/developer/articles/technical/intel-sdm.html), [Linux coretemp](https://github.com/torvalds/linux/blob/master/drivers/hwmon/coretemp.c) and [turbostat](https://github.com/torvalds/linux/blob/master/tools/power/x86/turbostat/turbostat.c).

## SFTP storage and Native updates

Native 13.1 exposes two writable mounts to the paired workstation.

| SFTP path | Dell location |
| --- | --- |
| `/workspace` | `L:\workspace` on the dedicated 20 GiB LABDATA partition |
| `/efi` | Root of the 260 MiB EFI system partition |

Open [OptiPlex-SFTP.cmd](client/OptiPlex-SFTP.cmd). The initial directory is `/` and lists both mounts. Use absolute paths or change directory to a mount. SSH file commands accept the same absolute paths. Relative SSH filenames continue to use the workspace.

```text
put demo.bin /workspace/projects/demo.bin
get /workspace/projects/demo.bin copy.bin
ls /efi/EFI/OptiPlexLab
```

To update Native while the Dell is running bare metal, build on the X570 and upload the resulting EFI application to the existing boot path.

```text
put native.efi /efi/EFI/OptiPlexLab/Native.efi
bye
```

Then run `reboot` over SSH. The boot menu already loads that filename. No change to BootOrder is needed for an ordinary Native update. A download of the installed file can verify its contents before rebooting. Both mounts allow direct writes and deletes. The transfer has no signing requirement or automatic rollback. An interrupted overwrite can leave an incomplete boot file, so let the upload finish before rebooting.

SFTP v3 supports listings, reads, writes, mkdir, rename, remove and rmdir. Renames stay within a mount. Parent traversal and client drive prefixes are rejected. Use ASCII names with letters, numbers, spaces and `._-+@()`. The server allows one open file and one directory per connection. FAT32 limits each file to 4 GiB minus one byte. Files are unencrypted on disk and timestamps are fixed.

The NVMe driver limits block access to the identified boot ESP and pinned LABDATA slice. Other disk partitions are outside these mounts. Standard files under the ESP, including Windows boot files and Console.key, are visible to the authenticated workstation. Preserve them when updating Native.

The filesystem uses [FatFs R0.16](https://elm-chan.org/fsw/ff/00index_e.html). The vendored zssh 0.5.0 adds the authenticated SFTP subsystem request. See the [SFTP v3 draft](https://datatracker.ietf.org/doc/html/draft-ietf-secsh-filexfer-02).

## UEFI boot settings over SSH

`boot` and `boot verify` read BootCurrent, BootNext, BootOrder and the descriptions of referenced Boot#### entries. `boot entry 0002` reads one entry. The following commands write settings and immediately read them back.

| Command | Action |
| --- | --- |
| `boot next 0002` | Select an existing active entry for the next boot |
| `boot clear-next` | Clear that override |
| `boot order 0002 0001 ...` | Replace BootOrder using existing active entries |

Use the identifiers reported by this Dell. BootNext is normally consumed by firmware on reboot. These commands use UEFI runtime variable services after ExitBootServices. They do not edit ACPI tables, Secure Boot keys or the motherboard BIOS image.

## Boot and recovery

- [Menu 08](source/menu) plays a two-second introduction followed by a three-second countdown. Bare Metal is the automatic selection. Space pauses, Up or Down changes selection, Enter starts it and Esc returns to firmware.
- The menu loads `Motion.bin` from `\EFI\OptiPlexLab` on the NVMe EFI system partition. The 1280 × 720 animation is centered on the display. The 256-color frames update only changed parts of the framebuffer. An unsupported video mode or unavailable animation starts Windows.
- [Native 13.1](source/native) saves the framebuffer address before leaving UEFI boot services. The boot processor writes text pixels and polls the Realtek RTL8168H. The application starts no additional CPUs. It has no Intel graphics modesetting driver.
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
| Native 13.1 limits | 100 runs of 100 checks each. APERF/time about 798 MHz, maximum non-turbo ratio 8x. No active or logged external PROCHOT, thermal, or power limit events observed. Adapter identification remains unconfirmed. |
| Native 13 CPU | i5-6500T, 4 cores and 4 threads, APIC 0 running. CPUID reported 800 MHz base and 3100 MHz maximum. The 10 ms active estimate was 800 MHz. [Intel lists a 2500 MHz base](https://www.intel.com/content/www/us/en/products/sku/88183/intel-core-i56500t-processor-6m-cache-up-to-3-10-ghz/specifications.html). The reason for the difference is unresolved. |
| Native 13 temperature | Boot core 27 C, package 29 C before the repeated timing test. TjMax 100 C. |
| Native 13 timing | 100 separate 100 ms samples, 137,037,908 loop intervals, 73 ns median in each window, 80 ns largest gap within this series. No SMI count change in the timed windows. An earlier single run had a 91 ns maximum. |
| Native 12.1 update | Uploaded over SFTP to /efi/EFI/OptiPlexLab/Native.efi while running Native 12, rebooted over SSH, returned as Native 12.1 and matched the uploaded file SHA-256. |
| Native 12.1 boot variables | BootNext write/read-back verified, consumed on reboot. BootOrder rewritten with its existing values and read-back verified. |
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

After building the menu and Native, run the storage test with QEMU x86-64, OVMF, Python 3, gdisk, mtools and dosfstools. It uses an isolated temporary disk image and substitutes QEMU's controller identity only in the disposable test build. The VM writes and reads a test file on its synthetic ESP after ExitBootServices. The result must match the host CRC32. Set `OVMF_CODE`, `OVMF_VARS` and `QEMU_DATA` to override the standard Linux paths.

```sh
bash source/native/check-storage.sh
unshare -n bash source/native/console/check-dual.sh
```

Builds write into each component's build directory and leave installed files alone. For the tested unsigned EFI binaries, download **OptiPlex-Lab-13.1.zip** from Releases and run `sha256sum -c SHA256SUMS` inside the extracted folder. The generated GitHub source archives omit binaries and animation data.
