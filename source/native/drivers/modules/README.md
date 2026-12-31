# Installed PCI drivers in C

An installed driver is a trusted x86-64 kernel program with a checked [NRD1 mailbox](../../dev/tiny/include/driver.h). The Console loads a snapshot from the workspace. A running instance keeps its own memory until it closes. Editing or deleting its file has no effect on the instance.

Installed drivers run in ring 0 on the foreground CPU. Drivers run directly from their own allocation in the shared address space. Rebuild fixed-address drivers from source before loading them. Driver code has full kernel memory and hardware access. There is no user-mode transition, address-space sandbox or time slice. Driver files are unsigned, so use trusted local code only; a fault or bad loop in a driver can stop or corrupt the machine.

## Try it in a Live VM

1. Use QEMU with `-machine q35 -device edu`. Boot the unsigned preview using x86-64 UEFI, a graphical display and an xHCI keyboard. Select **NativeOS Live**.
2. Press **F3**, enter `driver example edu`, then choose **Run → Build .nx64...** in Notepad. Save as `/workspace/edu.nx64`.
3. Return to Console and enter `driver load /workspace/edu.nx64`. The result includes a slot number. The example takes over the EDU BAR0 directly, reads its identification and checks the virtual-card register. Enter `driver list` to see **Ready** and **BAR verified**.
4. Use `driver run 1` to run another check. Open **Devices** to inspect the driver name, generation and status. Substitute your own slot for 1.
5. Edit the sample, build a second file and enter `driver replace 1 /workspace/new.nx64` when the slot is ready. Use `driver unload 1` to stop the driver. Shutdown also detaches it.

For an AHCI controller, use `driver example sata`. For an Intel 8086:A2B1 or 8086:A131 thermal sensor, use `driver example pch`. Choose a different filename for each build. The Console is local. In Live mode use temporary loads.

## Install for subsequent boots

Only install trusted code. A driver runs at ring 0 on every matching boot and can halt startup. The checksum detects accidental corruption. It cannot authenticate the author or protect against someone with physical write access.

| Local Console command | Effect |
| --- | --- |
| `driver load /workspace/name.nx64` | Attach for this session. Test a new build this way first. |
| `driver install /workspace/name.nx64` | Attach to a free matching PCI device and save a verified copy on the installed volume. |
| `driver list` | Show active slots, installation IDs and inactive installations. |
| `driver unload 1` | Stop runtime slot 1. A saved installation remains available next boot. |
| `driver uninstall 1` | Remove installation ID 1 and detach its active instance. |

Use the installation ID for uninstall and the runtime slot for run, unload or temporary replacement. To change a saved build, uninstall it and install the new file. Editing the original leaves the saved copy unchanged.

The [driver engine](../engine.h) restores [saved copies](installed.h) after mounting the data volume. Before running an image it checks the record digest, NX64 layout, PCI address, vendor, device, class, revision and existing ownership. A missing or changed device leaves the installation inactive. Each driver still goes through the usual match and attach checks. The current local driver ABI targets PCI. USB input uses the built-in HID drivers.

The volume's `/Drivers` directory is outside the exported workspace. For offline recovery, boot separate media and move the affected numbered `.NXD` file out of that directory on the NativeOS volume. Leave the EFI files intact.

## Match another PCI function

Enter `driver example pci` for a [complete SMBus example](../../dev/examples/pci.c). Use `driver_bind(ND_PCI, name)` and declare a class and mask with `driver_pci_class(0x0c0500, 0xffff00)` or an exact ID with `driver_match(vendor, device)`. Optionally narrow the revision using `driver_pci_revision(first, last)`. The loader refuses empty selection rules, invalid masks, busy functions and devices reserved for built-in drivers.

On attach or request, `driver_pci_info()` gives the current command, status, subsystem ID where available, and capability flags. The module can interpret the snapshot in C. The host refreshes it from the matching device, validates its identity and checks ownership on every request. No change to Native.efi is needed for another reader of those fields.

Run `driver check` in Console or a provisioned SSH session. The diagnostic compiles only the bundled PCI, PCH and SATA readers. It skips missing or occupied devices and reports the PCI address, result and cleanup status. It accepts no path or source. Use `dma` to see the active core DMA channels.

## What can a module do?

The NRD1 mailbox is the loader protocol and a small host-adapter interface. It is not a privilege boundary: a ring-0 driver can access memory and hardware directly. Loading still requires the driver to answer `ND_IDENTIFY` and later events with a valid NRD1 reply. The host-mediated operations below are optional:

| Profile | Host input | Allowed request |
|---|---|---|
| ND_PCI | Standard configuration fields from an unoccupied PCI function | Read-only snapshot |
| ND_EDU | PCI config address, BAR0 location and length, and the physical address of a 4 KiB scratch page | Driver owns the BAR directly; the host enables memory decode and restores the command on detach |
| ND_PCH | Raw reading from an enabled Intel sensor | Read only |
| ND_SATA | Implemented port mask of an active AHCI controller | Read only |

Call `driver_bind(profile, name)` on every event. During identification, optionally use `driver_match(vendor, device)` to narrow the profile to an exact PCI ID. Native chooses the first available matching PCI function by bus, device and function. Attach receives the device identity, revision, generation and bounded input. Return zero to accept, or a nonzero status to decline. Store persistent values in `driver_state[0..7]`. Use `driver_status(text)` for up to 64 printable characters.

An `ND_EDU` driver receives the physical address of its 4 KiB scratch page in `driver_pci_info()->dma_lo`/`dma_hi`; the same page is available as `ND_SCRATCH`. It can program the device's DMA engine or registers through BAR0 directly. The shared DMA engine admits that page before the address is published.

## Resource ownership

Each callback runs at CPL0 on core 0 and returns before the host reads its mailbox reply. The runtime does not preempt a callback. Keep callbacks short and return control to the foreground.

The host validates NRD1 replies and chooses which PCI function a profile may bind. For `ND_EDU` it enables PCI memory decode, then restores the original command on detach. The driver owns the BAR, registers and any DMA it programs. In Native-managed mode each device gets a separate DMA domain. The driver must drain transfers before detaching. See [DMA ownership](../../core/ENGINE.md). NRD1 keeps detach at event 4. Event 3 is retired. Drivers built with the interim event 3 header need rebuilding. Unload calls `ND_DETACH`, releases the driver's image pages and returns the device to the unowned list.

Drivers are unsigned and execute with kernel privilege. Native's built-in Ethernet, NVMe, graphics, audio, USB and wireless drivers keep ownership of their controllers; the loader refuses functions they own.

## Verification

On a physical OptiPlex 3050 running 21.4, the PCI reader identified the Intel A2A3 SMBus controller. The PCH reading and the two implemented SATA ports matched the built-in `sensors` and `sata` reports. Twelve consecutive checks left no drivers loaded. Free managed memory was unchanged.

Run `bash check.sh` in `source/native` to test compiler, validation, lifecycle, BAR handoff and page-table construction. After building the reference image, run `bash check-storage.sh` for a disposable QEMU test with two EDU devices, on-target compilation, direct BAR ownership, replacement, unload, shutdown and an AHCI reading.
