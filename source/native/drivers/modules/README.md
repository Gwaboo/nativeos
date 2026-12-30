# Installed PCI drivers in C

An installed driver is a trusted x86-64 kernel program with a checked [NRD1 mailbox](../../dev/tiny/include/driver.h). The Console loads a snapshot from the workspace. A running instance keeps its own memory until it closes. Editing or deleting its file has no effect on the instance.

Installed drivers run in ring 0 on the foreground CPU. Each callback executes at CPL0 in a cloned kernel address space that keeps every host mapping and places the driver's code, data and stack at the fixed NX64 addresses. Driver code has full kernel memory and hardware access. There is no user-mode transition, address-space sandbox or time slice. Driver files are unsigned, so use trusted local code only; a fault or bad loop in a driver can stop or corrupt the machine.

## Try it in a Live VM

1. Use QEMU with `-machine q35 -device intel-iommu,intremap=off,caching-mode=off -device edu` and keep the default DMA mask. Boot the unsigned preview using x86-64 UEFI, a graphical display and an xHCI keyboard. Select **Run Live**.
2. Press **F3**, enter `driver example edu`, then choose **Run → Build .nx64...** in Notepad. Save as `/workspace/edu.nx64`.
3. Return to Console and enter `driver load /workspace/edu.nx64`. The result includes a slot number. The example submits a word through the device and requests it back. Enter `driver list` to see **DMA verified** after the two interrupts.
4. Use `driver run 1` to request a fresh transfer. Open **Devices** to inspect the driver name, generation and status. Substitute your own slot for 1.
5. Edit the sample, build a second file and enter `driver replace 1 /workspace/new.nx64` when the slot is ready. Use `driver unload 1` to stop the driver. Shutdown also requests a stop.

For an AHCI controller, use `driver example sata`. For an Intel 8086:A2B1 or 8086:A131 thermal sensor, use `driver example pch`. Choose a different filename for each build. The Console is local and registration lasts for the current boot.

## Match another PCI function

Enter `driver example pci` for a [complete SMBus example](../../dev/examples/pci.c). Use `driver_bind(ND_PCI, name)` and declare a class and mask with `driver_pci_class(0x0c0500, 0xffff00)` or an exact ID with `driver_match(vendor, device)`. Optionally narrow the revision using `driver_pci_revision(first, last)`. The loader refuses empty selection rules, invalid masks, busy functions and devices reserved for built-in drivers.

On attach or request, `driver_pci_info()` gives the current command, status, subsystem ID where available, and capability flags. The module can interpret the snapshot in C. The host refreshes it from the matching device, validates its identity and checks ownership on every request. No change to Native.efi is needed for another reader of those fields.

Run `driver check` in Console or a provisioned SSH session. The diagnostic compiles only the bundled PCI, PCH and SATA readers. It skips missing or occupied devices and reports the PCI address, result and cleanup status. It accepts no path or source. Use `dma` to see live and draining channels, active grants and quarantined drivers.

## What can a module do?

The NRD1 mailbox is the loader protocol and a host-adapter interface. It is not a privilege boundary: a ring-0 driver can access memory and hardware directly. Loading still requires the driver to answer `ND_IDENTIFY` and later events with a valid NRD1 reply. The host-mediated operations below are optional; a driver can instead access hardware itself during its callbacks:

| Profile | Host input | Allowed request |
|---|---|---|
| ND_PCI | Standard configuration fields from an unoccupied PCI function | Read only |
| ND_EDU | Inversion check on attach and request, returned word on completion | A single 32-bit loopback through QEMU EDU DMA |
| ND_PCH | Raw reading from an enabled Intel sensor | Read only |
| ND_SATA | Implemented port mask of an active AHCI controller | Read only |

Call `driver_bind(profile, name)` on every event. During identification, optionally use `driver_match(vendor, device)` to narrow the profile to an exact PCI ID. Native chooses the first available matching PCI function by bus, device and function. Attach receives the device identity, revision, generation and bounded input. Return zero to accept, or a nonzero status to decline. Store persistent values in `driver_state[0..7]`. Use `driver_status(text)` for up to 64 printable characters. Only EDU attach and request may use `driver_transfer(word)`. Completion cannot submit another transfer.

## Resource ownership

Each callback runs at CPL0 on core 0. The driver image runs at the fixed NX64 addresses in a cloned address space that retains the host identity map, so the driver can reach kernel memory, device registers and PCI configuration space directly. The runtime does not preempt a callback. Keep callbacks short and return control to the foreground.

The host still validates NRD1 replies, owns the EDU DMA page and watches its transfer deadline. The host chooses the physical page, register addresses, transfer length and IRQ vector. Each EDU endpoint sees one private 4 KiB page at IOVA 0x1000 through its [VT-d domain](../iommu/README.md). The physical address stays private. An IRQ queues a check for each pending device. A foreground turn services one binding and verifies its device state. Idle bindings have no periodic timer. The 1.5 second one-shot watchdog covers both transfer phases.

A replacement has to pass identification and attach before the old image is released. Stop refuses new work. A pending outbound stop consumes the completion without submitting the return leg. After the transfer ends, the host disables bus mastering, restores the MSI state, revokes the mapping, and scrubs the reserved page. Unconfirmed stops retain the binding and memory, block power handoff and allow a later `driver unload N` retry. A late interrupt alone cannot free pages.

Drivers are unsigned and execute with kernel privilege. The NRD1 profiles still expose only the fixed mediated operations listed above; other device operations can be implemented directly by a ring-0 driver. Native's built-in Ethernet, NVMe, graphics, audio, USB and wireless drivers keep ownership of their controllers. The loadable EDU path needs the supported virtual Q35 remapper described above.

## Verification

On a physical OptiPlex 3050 running 21.4, the PCI reader identified the Intel A2A3 SMBus controller. The PCH reading and the two implemented SATA ports matched the built-in `sensors` and `sata` reports. Twelve consecutive checks left no drivers or quarantined bindings. Free managed memory was unchanged. Native reported no usable VT-d remapper on that boot. The DMA results below apply to QEMU.

Run `bash check.sh` in `source/native` to test the compiler, validation, lifecycle, timeout quarantine and shared interrupts. After building the reference image, run `bash check-storage.sh` for a disposable QEMU test with two EDU devices, on-target compilation, replacement, cancellation, shutdown and an AHCI reading. Run `NATIVE_VM_IOMMU=0 bash check-storage.sh` to check refusal of unprotected DMA while the read-only profiles keep working.
