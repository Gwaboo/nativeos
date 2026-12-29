# NativeOS setup guide

[Overview](README.md) · [Source map](source/native/README.md) · [Event engine](source/native/core/ENGINE.md)

## Build and test

Run the [desktop build](README.md#build-and-test) first. Use x86-64 Linux or WSL with GNU-EFI, GCC, make, binutils, file, Rust, Cargo, Python 3.10+, cryptography and ca-certificates. The default TinyCC guest build also needs Clang with a RISC-V target, LLD and llvm-objcopy. The host tests use AddressSanitizer and UBSan. The first build downloads locked Rust dependencies. Set `EFI_PREFIX` if GNU-EFI is installed outside `/usr`.

### Build the portable ISO

Use x86-64 Linux or WSL with Python 3.10 or later, Python cryptography, xorriso, dosfstools, mtools, gdisk, GNU-EFI, GCC, binutils, file, Rust and Cargo. The automated boot test also uses QEMU and OVMF. Under Ubuntu the extra packages include `clang lld llvm make ca-certificates python3-cryptography xorriso dosfstools mtools gdisk qemu-system-x86 ovmf`.

```sh
cd source/native
bash media/pack.sh
bash packages/check.sh
python3 media/check.py build/portable/NativeOS.iso --screens build/proof
```

The [portable guide](source/native/media/README.md) covers Live, install requirements and recovery. The ISO uses a shared FAT boot partition for optical and USB boot. The readme sits in the optical filesystem. Use a UEFI VM with 512 MiB or more and an xHCI keyboard. The image is unsigned. Confirm its SHA-256 against the separately supplied checksum before booting it. The optional 1920 × 1080 wallpaper is loaded from `build/Alpine.bgrx` or the file named by `NATIVE_WALLPAPER`. A clean source checkout uses a solid background if the asset is absent.

The production test creates its own files in a temporary directory. It runs a Live session, cancels an installation, verifies the original disk hash, installs to an empty partition, checks for rejected repeat installs, installs both apps, the audio profile and the HDA filter, exercises TinyCC and a local C window, restarts without the ISO and checks adjacent bytes and the FAT filesystem. It does not mount a host drive or use the network.

See [Store signing](source/native/packages/README.md) before making a release. Version 21.1 pins the owner’s public key. Keep the signing file outside the repository and retain a protected backup of the signing account. Verify live downloads with the optional [network test](source/native/network/https/README.md). The manual [release workflow](.github/workflows/native-preview.yml) on the 2026 mirror builds and tests on main. It stages an ISO, catalogue and checksums for review in a draft release. Ordinary main pushes keep using the separate source mirror workflow.

### Try the desktop in QEMU

Install QEMU for x86-64, OVMF, Python 3, mtools and dosfstools. From the repository root, run the production image with a temporary disk and emulated USB keyboard.

```sh
bash source/native/check-power.sh
```

This automated check opens Start, cancels one power request, then shuts down the guest. For the broader storage and device suite, add G++, gdisk, exfatprogs and ntfs-3g. The menu encoder generates the animation used by the test image.

```sh
bash source/menu/make.sh
bash source/menu/build.sh
NATIVE_VM_CPU=max bash source/native/check-storage.sh
```

The [VM harness](source/native/check-storage.sh) uses disposable disks and an instrumented copy of NativeOS. Set `OVMF_CODE`, `OVMF_VARS` and `QEMU_DATA` if your distribution stores these files outside the default paths.

The [SSH](source/native/services/console/check.sh) and [SFTP](source/native/services/console/check-dual.sh) tests use temporary keys in an isolated network namespace. They require TUN, iproute2, OpenSSH and Python 3.

## Reference machine

The following details describe the existing OptiPlex setup. The [NVMe profile](source/native/platform/optiplex.h) and [partition checks](source/native/filesystem/labdisk.h) bind disk access to that layout. The Windows launchers in [client](client) assume the original network address and key paths.

### Boot and recovery

The [boot menu](source/menu) loads `Motion.bin` and `Native.efi` from `\EFI\OptiPlexLab`. Space pauses the countdown. Use the arrow keys and Enter to select **Bare Metal** or **Windows**, or Esc to return to firmware.

On the reference PC, F12 lets you select the Windows drive directly. The [recovery application](source/recovery) can start Windows from removable media. Build it with `bash source/recovery/build.sh`. The [Windows-first script](recovery/Windows-First.cmd) changes the original machine’s boot order and is specific to that setup.

### SSH and SFTP

The [console](source/native/services/console) uses the account `lab` on TCP port `2222`. Each machine needs a private `\EFI\OptiPlexLab\Console.key` file containing the 32-byte Ed25519 host seed followed by the workstation’s 32-byte public key. Keep this file private and out of source control. SSH stays off without provisioning.

On the reference workstation, the launchers use `lab_ed25519` and `known_hosts` under `%LOCALAPPDATA%\OptiPlexLab`. Verify the displayed IP address and pinned host key before connecting. Keep the service on a trusted LAN.

Use `help` to see available commands. Try `status`, `board`, `net` and `irq` to inspect the running machine. The `boot verify` command reads the current firmware boot entries.

SFTP exposes the workspace at `/workspace`, the EFI system partition at `/efi` and supported removable volumes at `/usb`, `/usb2` and so on. **Writes under `/efi` can affect Windows, NativeOS and the private host key.** Keep a recovery copy and verify any replacement before restarting. An interrupted overwrite can leave the machine unbootable. There is no automatic rollback.
