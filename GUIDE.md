# NativeOS setup guide

[Overview](README.md) · [Source map](source/native/README.md) · [Event engine](source/native/core/ENGINE.md)

## Build and test

Run the [desktop build](README.md#build-and-test) first. Use an x86-64 Linux environment with GNU-EFI, GCC, binutils, `file`, Rust and Cargo. The host tests use AddressSanitizer and UBSan. The first build downloads locked Rust dependencies. Set `EFI_PREFIX` if GNU-EFI is installed outside `/usr`.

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
