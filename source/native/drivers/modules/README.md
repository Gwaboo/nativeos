# Local PCI drivers in C

A local driver is an x86-64 program with a checked [NRD1 mailbox](../../dev/tiny/include/driver.h). The Console loads a snapshot from the workspace. A running instance keeps its own memory until it closes. Editing or deleting its file has no effect on the instance.

## Try it in a Live VM

1. Add a QEMU EDU device with `-device edu` and keep its default DMA mask. Boot the unsigned preview using x86-64 UEFI, a graphical display and an xHCI keyboard. Select **Run Live**.
2. Press **F3**, enter `driver example edu`, then choose **Run → Build .nx64...** in Notepad. Save as `/workspace/edu.nx64`.
3. Return to Console and enter `driver load /workspace/edu.nx64`. The result includes a slot number. The example submits a word through the device and requests it back. Enter `driver list` to see **DMA verified** after the two interrupts.
4. Use `driver run 1` to request a fresh transfer. Open **Devices** to inspect the driver name, generation and status. Substitute your own slot for 1.
5. Edit the sample, build a second file and enter `driver replace 1 /workspace/new.nx64` when the slot is ready. Use `driver unload 1` to stop the driver. Shutdown also requests a stop.

For an AHCI controller, use `driver example sata`. For an Intel 8086:A2B1 or 8086:A131 thermal sensor, use `driver example pch`. Choose a different filename for each build. The Console is local and registration lasts for the current boot. Opening a file as an application grants no hardware access.

## What can a module do?

| Profile | Host input | Allowed request |
|---|---|---|
| ND_EDU | Inversion check on attach and request, returned word on completion | A single 32-bit loopback through QEMU EDU DMA |
| ND_PCH | Raw reading from an enabled Intel sensor | Read only |
| ND_SATA | Implemented port mask of an active AHCI controller | Read only |

The host accepts these three profiles. New hardware operations require a reviewed host adapter. The sensor profiles never enable registers, change temperatures or access disk contents. Existing built-in storage, graphics and network drivers retain ownership of their controllers.

Call `driver_bind(profile, name)` on every event. During identification, optionally use `driver_match(vendor, device)` to narrow the profile to an exact PCI ID. Native chooses the first available matching PCI function by bus, device and function. Attach receives the device identity, revision, generation and bounded input. Return zero to accept, or a nonzero status to decline. Store persistent values in `driver_state[0..7]`. Use `driver_status(text)` for up to 64 printable characters. Only EDU attach and request may use `driver_transfer(word)`. Completion cannot submit another transfer.

## Resource ownership

Each callback runs in user mode on core 0 with private page tables, a non-executable stack and a budget of four 250 µs slices. The timer may preempt it sooner. This budget gives no hard wall-clock latency guarantee. The host checks the response, including the profile, identity, name, generation and operation.

The host chooses the physical page, register addresses, transfer length and IRQ vector. EDU uses one host-owned page within its default 28-bit DMA range. An IRQ queues a check for each pending device. A foreground turn services one binding and verifies its device state. Idle bindings have no periodic timer. The 1.5 second one-shot watchdog covers both transfer phases.

A replacement has to pass identification and attach before the old image is released. Stop refuses new work. A pending outbound stop consumes the completion without submitting the return leg. The host restores PCI state before freeing the DMA page. Unconfirmed stops retain the binding and memory, block power handoff and allow a later `driver unload N` retry. A late interrupt alone cannot free pages.

Use trusted local files and a disposable VM. Driver files are unsigned. The host mediates access to approved devices. It supplies no IOMMU containment for faulty or hostile physical hardware and supports no arbitrary PCI register access or hot replacement of boot controllers.

## Verification

Run `bash check.sh` in `source/native` to test the compiler, validation, lifecycle, timeout quarantine and shared interrupts. After building the reference image, run `bash check-storage.sh` for a disposable QEMU test with two EDU devices, on-target compilation, replacement, cancellation, shutdown and an AHCI reading.
