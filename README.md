# NativeOS

A lightweight desktop that boots through UEFI and runs directly on x86-64 PC hardware. Once the firmware hands over control, NativeOS runs its own drivers, event loop and window system without a host kernel.

[Desktop tour](https://terrafirma2026.github.io/nativeos/) · [Source map](source/native/README.md) · [Roadmap](source/native/design/README.md)

[![NativeOS desktop showing storage and CPU activity](docs/assets/together.webp)](https://terrafirma2026.github.io/nativeos/#desktop)

## Desktop

Press the Windows key to open Start. Browse drives in **Computer**, manage files in **Files**, edit text in **Notepad** or watch CPU and memory activity in **Monitor**. Open **Console** and type `help` for commands.

The [event engine](source/native/core/ENGINE.md) runs the desktop and device events on core 0. You choose which worker cores run additional jobs. One-shot timers use CPU timestamps, with deadlines expressed in ticks or nanoseconds.

## Hardware

NativeOS discovers devices at boot. The desktop works offline. Current [drivers](source/native/drivers) include xHCI for USB, Realtek RTL8168H Ethernet and NVMe storage. The Dell OptiPlex 3050 is the reference PC for hardware measurements.

## Try the 21.0 preview

Boot the [portable image](source/native/media/README.md) in a UEFI virtual machine. Press Enter or wait eight seconds for **Run Live**. The desktop works offline in a 32 MiB RAM workspace. Live changes disappear at shutdown. The optional installer only accepts a dedicated, empty FAT32 EFI partition labelled NATIVEOS on a compatible NVMe drive. Leave existing Windows partitions alone.

Open **Start → Store**. Install and open Elapsed, then launch a second timer from Start. Install **Counter**, choose **Edit** and press **F5** in Notepad. The program sums 1 through 10 and returns 55. Change 10 to 20 and run it again for 210.

The [Store](source/native/packages/README.md) accepts a signed two-app catalogue. Executable objects must also match a reviewed build. Notepad supports a [bounded subset of C](source/native/dev/README.md). The image is unsigned and experimental. General third-party applications and downloadable drivers still require isolation.

## Build and test

On x86-64 Linux or WSL, install GNU-EFI, GCC, binutils, Rust, Cargo, Python 3 and file. The [setup guide](GUIDE.md) lists the ISO dependencies. Run from the repository root.

```sh
bash source/native/check.sh
bash source/native/media/pack.sh
```

The portable build produces `source/native/build/portable/NativeOS.iso` without changing boot settings. The separate command `bash source/native/build.sh` builds the [Dell reference profile](source/native/platform/optiplex.h). See the [setup guide](GUIDE.md) for virtual machine tests, the Windows boot menu, SSH and recovery.
