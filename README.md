# OptiPlex Lab

A UEFI boot menu for the Dell OptiPlex 3050. Choose Windows or run a single-processor Ethernet and display application after `ExitBootServices`.

[Download the tested Menu 08 and Native 07 build](https://github.com/terrafirma2021/optiplex-lab/releases/tag/v08) · [Boot controls, recovery and test results](README.txt)

## What runs where

- [Menu 08](source/menu) plays a precomputed animation from the EFI system partition. The Dell measured 59.9 FPS across 300 frames. Press Space to pause, use the arrows to select and Enter to start. Left alone, it boots Bare Metal.
- [Native 07](source/native) writes text to the framebuffer configured by UEFI and drives the Realtek RTL8168H directly. The boot processor polls Ethernet and updates the screen. DHCP, ARP and ICMP echo work. There is no SSH service in this release.
- [Recovery](source/recovery) starts Windows. The [Windows-first script](recovery/Windows-First.cmd) is specific to the original Dell and its firmware boot entries.

## Build and test

Use x86-64 Linux with GNU-EFI, GCC, G++, binutils, file, AddressSanitizer and UBSan. Set `EFI_PREFIX` if GNU-EFI is installed outside `/usr`.

```sh
bash source/menu/make.sh
bash source/menu/build.sh
bash source/native/build.sh
bash source/native/check.sh
bash source/recovery/build.sh
```

Each component writes into its own build directory. The release ZIP includes the generated animation and unsigned EFI binaries. Run `sha256sum -c SHA256SUMS` inside the extracted ZIP to verify them.

This is hardware-specific lab software. The NIC identity, network configuration, diagnostic destination and recovery paths are specific to the test machines. Keep the Dell on the trusted lab LAN.

