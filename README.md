# NativeOS

A lightweight desktop that boots through UEFI and runs directly on x86-64 PC hardware. Once the firmware hands over control, NativeOS runs its own drivers, event loop and window system without a host kernel.

[Desktop tour](https://terrafirma2026.github.io/nativeos/) · [Source map](source/native/README.md) · [Roadmap](source/native/design/README.md)

[![NativeOS desktop showing storage and CPU activity](docs/assets/together.webp)](https://terrafirma2026.github.io/nativeos/#desktop)

## Desktop

Press the Windows key to open Start. Browse drives in **Computer**, manage files in **Files**, edit text in **Notepad** or watch CPU and memory activity in **Monitor**. Open **Console** and type `help` for commands.

The [event engine](source/native/core/ENGINE.md) runs the desktop and device events on core 0. You choose which worker cores run additional jobs. One-shot timers use CPU timestamps, with deadlines expressed in ticks or nanoseconds.

## Hardware

NativeOS discovers devices at boot. The desktop works offline. Current [drivers](source/native/drivers) include xHCI for USB, Realtek RTL8168H Ethernet and NVMe storage. The Dell OptiPlex 3050 is the reference PC for hardware measurements.

## Try the 21.4 preview

Boot the [portable image](source/native/media/README.md) in a UEFI virtual machine. Press Enter or wait eight seconds for **Run Live**. The desktop works offline in a 32 MiB RAM workspace. Live changes disappear at shutdown. The optional installer only accepts a dedicated, empty FAT32 EFI partition labelled NATIVEOS on a compatible NVMe drive. Leave existing Windows partitions alone.

Open **Start → Store**. Install and open Elapsed, then launch a second timer from Start. Install **Counter**, choose **Edit** and press **F5** in Notepad. The program sums 1 through 10 and returns 55. Change 10 to 20 and run it again for 210.

Press **F3**, enter `app c` and choose **Run → Run x86-64** in Notepad. Space pauses the **Ten ticks** demo and Enter restarts it. Press Esc to return to your code. Choose **Run → Build .nx64...** to save the program and launch it from Files. See the [C window API](source/native/dev/README.md#a-window-in-c) and [application runtime](source/native/apps/x64/README.md).

Press **F3** and enter `driver check` to compile and test the bundled read-only PCI drivers. Open `driver example pci` in Console to edit a [local C driver](source/native/drivers/modules/README.md) in Notepad. Use `dma` to see the active channels, quarantined devices and DMA isolation status. The EDU transfer example requires a [supported QEMU Q35 remapper](source/native/drivers/iommu/README.md).

With wired Ethernet online, press **U** inside Store to [check for a catalogue](source/native/network/https/README.md). The bundled [Store](source/native/packages/README.md) includes Elapsed, Counter, a Dell ALC255 profile and an HDA preview filter. The audio extension only activates on matching hardware. The EFI image is unsigned and experimental. Use trusted local apps in a disposable VM.

## Build and test

On x86-64 Linux or WSL, install GNU-EFI, GCC, binutils, Clang with RV64 support, LLD, LLVM, make, Rust, Cargo, Python 3, cryptography, CA certificates and file. The [setup guide](GUIDE.md) lists the ISO dependencies. Run from the repository root.

```sh
bash source/native/check.sh
bash source/native/media/pack.sh
```

The portable build produces `source/native/build/portable/NativeOS.iso` without changing boot settings. The separate command `bash source/native/build.sh` builds the [Dell reference profile](source/native/platform/optiplex.h). See the [setup guide](GUIDE.md) for virtual machine tests, the Windows boot menu, SSH and recovery.
