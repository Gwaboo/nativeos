# NativeOS

A lightweight desktop that boots through UEFI and runs directly on x86-64 PC hardware. Once the firmware hands over control, NativeOS runs its own drivers, event loop and window system without a host kernel.

[Desktop tour](https://terrafirma2026.github.io/nativeos/) · [Source map](source/native/README.md) · [Roadmap](source/native/design/README.md)

[![NativeOS desktop showing storage and CPU activity](docs/assets/together.webp)](https://terrafirma2026.github.io/nativeos/#desktop)

## Desktop

Press the Windows key to open Start. Browse drives in **Computer**, manage files in **Files**, edit text in **Notepad** or watch CPU and memory activity in **Monitor**. Open **Console** and type `help` for commands.

The [event engine](source/native/core/ENGINE.md) runs the desktop and device events on core 0. You choose which worker cores run additional jobs. One-shot timers use CPU timestamps, with deadlines expressed in ticks or nanoseconds.

## Hardware

NativeOS discovers devices at boot. The desktop works offline. Current [drivers](source/native/drivers) include xHCI for USB, Realtek RTL8168H Ethernet and NVMe storage. The Dell OptiPlex 3050 is the reference PC for hardware measurements.

**Trying NativeOS on another PC?** Start in QEMU. The current [storage profile](source/native/platform/optiplex.h) checks the reference machine’s partition IDs and layout before enabling NVMe access. A portable ISO with **Run Live** and **Install** is in development.

## Build and test

On x86-64 Linux or WSL, install GNU-EFI, GCC, binutils, Rust and Cargo. Run these commands from the repository root.

```sh
bash source/native/build.sh
bash source/native/check.sh
```

The build produces `source/native/build/native.efi` and leaves your boot settings untouched. See the [setup guide](GUIDE.md) for virtual machine tests, the Windows boot menu, SSH and recovery.
