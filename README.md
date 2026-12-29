# NativeOS

A lightweight desktop that boots through UEFI and runs directly on x86-64 PC hardware. Once the firmware hands over control, NativeOS runs its own drivers, event loop and window system without a host kernel.

[Desktop tour](https://terrafirma2026.github.io/nativeos/) · [Source map](source/native/README.md) · [Roadmap](source/native/design/README.md)

[![NativeOS desktop showing storage and CPU activity](docs/assets/together.webp)](https://terrafirma2026.github.io/nativeos/#desktop)

## Desktop

Press the Windows key to open Start. Browse drives in **Computer**, manage files in **Files**, edit text in **Notepad** or watch CPU and memory activity in **Monitor**. Open **Console** and type `help` for commands.

The [event engine](source/native/core/ENGINE.md) runs the desktop and device events on core 0. You choose which worker cores run additional jobs. One-shot timers use CPU timestamps, with deadlines expressed in ticks or nanoseconds.

## Hardware

NativeOS discovers devices at boot. The desktop works offline. Current [drivers](source/native/drivers) include xHCI for USB, Realtek RTL8168H Ethernet and NVMe storage. The Dell OptiPlex 3050 is the reference PC for hardware measurements.

## Try the 21.1 preview

Boot the [portable image](source/native/media/README.md) in a UEFI virtual machine. Press Enter or wait eight seconds for **Run Live**. The desktop works offline in a 32 MiB RAM workspace. Live changes disappear at shutdown. The optional installer only accepts a dedicated, empty FAT32 EFI partition labelled NATIVEOS on a compatible NVMe drive. Leave existing Windows partitions alone.

Open **Start → Store**. Install and open Elapsed, then launch a second timer from Start. Install **Counter**, choose **Edit** and press **F5** in Notepad. The program sums 1 through 10 and returns 55. Change 10 to 20 and run it again for 210.

Choose **Run → Run with TinyCC** in Notepad to compile C on the PC. The [compiler and its output](source/native/dev/README.md) run in a bounded RV64 guest with 4 MiB of temporary memory. For a windowed app, press **F3** and enter `app example`. Use `app edit` to change the countdown and [save your own app](source/native/apps/README.md).

With wired Ethernet online, press **U** inside Store to [download a catalogue](source/native/network/https/README.md). The signed [Store](source/native/packages/README.md) offers Elapsed, Counter and an ALC255 audio profile. Each update requires an explicit install. Native executable objects must match a reviewed build. Downloaded audio settings apply only to matching hardware. The EFI image is unsigned and experimental.

## Build and test

On x86-64 Linux or WSL, install GNU-EFI, GCC, binutils, Clang with RV64 support, LLD, LLVM, make, Rust, Cargo, Python 3, cryptography, CA certificates and file. The [setup guide](GUIDE.md) lists the ISO dependencies. Run from the repository root.

```sh
bash source/native/check.sh
bash source/native/media/pack.sh
```

The portable build produces `source/native/build/portable/NativeOS.iso` without changing boot settings. The separate command `bash source/native/build.sh` builds the [Dell reference profile](source/native/platform/optiplex.h). See the [setup guide](GUIDE.md) for virtual machine tests, the Windows boot menu, SSH and recovery.
