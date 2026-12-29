# Native display driver

Native 20.25 keeps one C renderer. The CPU draws the scene. The GPU display engine reads completed pixels and sends them to the monitor. This driver does not submit 3D, compute or blitter commands.

## Ownership

[Firmware discovery](firmware.h) records up to eight non-overlapping, active linear GOP surfaces before handoff. It validates pitch, format, size and address range. It reads the optional [UEFI active EDID](https://uefi.org/specs/UEFI/2.10/12_Protocols_Console_Support.html#efi-edid-active-protocol) on the corresponding handle and retains only a matching name and timing hint. No GOP calls or firmware pointers are needed after handoff.

For PCI 8086:1912 the [driver](driver.h) checks the assigned PCI resources, enabled memory decode, the primary aperture and uncached register mapping. [Connector discovery](ports.h) uses the Sunrise Point live HPD pins and active DDI and transcoder routing. It never clears shared interrupt flags. Firmware must have enabled HPD sensing. A high signal establishes connection, not a working link. A hub carrying multiple DisplayPort streams cannot be resolved into independent monitors here.

The [plane checks](skylake.h) verify a running pipe, the live surface address, linear format, offset, dimensions and pitch before assigning an independent desktop. The driver uses the existing status timer and a one-shot confirmation after a detected change. A manual rescan reads the live pins immediately. This path preserves the firmware mode and does not change link training, PLLs, watermarks, power wells or graphics page tables. See Intel's [Skylake programmer reference](https://www.intel.com/content/www/us/en/docs/graphics-for-linux/developer-reference/1-0/skylake.html), volumes 2c and 12.

## Presentation

- A single verified Intel scanout can use the current scanline to choose the starting row for a large redraw. This is a best effort to reduce visible tearing, with no wait for a refresh.
- The optional Intel flip path requires one eligible active plane and proof that both scanout surfaces, alignment and prefetch allowance fit within the firmware-provided memory and the aperture. The next page stays unavailable until a timer observes the hardware latch. A timeout disables flipping and tracks the live page, including a late latch. A missing BAR length disables this optimization.
- [QEMU Standard VGA](https://www.qemu.org/docs/master/specs/standard-vga.html) uses the [DISPI vertical offset](bochs.h) when the current mode, mapped video RAM and virtual height support two pages. It checks the result after each change. This path does not imply vblank synchronization.
- Page flipping allocates one more retained command list from the page pool. Each page has independent damage history. A CPU framebuffer-sized copy is unnecessary. The direct path keeps the existing two scene lists.

## Multiple monitors

[Layout validation](layout.h) requires one primary and an edge-connected set of non-overlapping rectangles. [Output routing](output.h) clips strips to the correct pitch on each output, skips gaps and bounds pointer motion. Surfaces must have matching color order. Mirrored endpoints are shown once per connector and share one draw target. The virtual desktop is bounded to 16384 pixels per dimension.

[Display settings](../../ui/apps/settings/displays.h) and Device Manager read the same monitor revision. A saved [preference record](../../ui/adapters/display_store.h) contains geometry, display IDs, scale and a CRC. The driver validates the live topology again on restore. Changes use the existing workspace lock, verify readback and leave an unrelated file with the same name alone.

Use `gpu` in the local or primary SSH console for diagnostics. Use `desktop display` over SSH to open Settings. [Host tests](../../tests/gpu) use synthetic PCI, EDID and MMIO inputs. The storage VM exercises real emulated DISPI changes. Physical Skylake validation requires a separate boot and cable test.
