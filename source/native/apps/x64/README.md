# Stage 3 · Native application loading

Press **F3**, type `app c` and press Enter. Choose **Run → Run x86-64** in Notepad. **Ten ticks** opens in a standard desktop window. Space pauses or resumes, Enter restarts and Esc closes it. The sample stays in Notepad for editing. To save the executable, use **Run → Build .nx64...** and choose a new path. Open the saved file in Files and confirm **Run**, or use `app run /workspace/Documents/Ticks.nx64` in Console.

The development image is experimental. Use trusted inputs in a disposable UEFI VM. QEMU tests cover application launch, preemption, memory permissions and ring-0 driver execution. Application code runs in user mode; installed drivers run in ring 0 with kernel privilege. These functional tests do not establish security against untrusted programs.

## What runs where

| Program | Entry | Lifetime |
| --- | --- | --- |
| Local NX64 | A flat x86-64 image built by [TinyCC](../../dev/tiny/README.md) | Return an integer to Console or Notepad, or request a window via [native.h](../../dev/tiny/include/native.h) |
| Installed Elapsed | The reviewed text section of a pinned ELF object | One address space per window, including across updates or removal |
| Built-in Elapsed | Linked desktop code | Used when no package is installed |
| NAPP | Bounded [text interpreter](../napp.h) | Shares one local window slot with NX64 |
| [Installed PCI driver](../../drivers/modules/README.md) | Trusted ring-0 NX64 image using the NRD1 driver protocol | One instance per matched function until unload or shutdown |
| HDA filter | Signed [audio instructions](../../drivers/audio/README.md) | Matched to the installed driver and copied for a single preview |

The application loader has no path for general ELF, PE, kernel modules or device register access. Its entry points are local desktop actions. A stored file never starts just because the folder was opened. Installed drivers use the separate `driver load` path and always run at CPL0, so only use trusted driver images.

## Memory and scheduling

Each application launch uses private four-level [page tables](address.h). User code and return stubs are read-only and executable. Data and stack are writable and non-executable. The handoff page, interrupt table and transition code are supervisor-only. The rest of the host's RAM, its framebuffer and device registers have no user mapping. Code and writable state have separate mappings even during an update.

Installed drivers are different from applications. A `driver load` image runs at CPL0 in a cloned kernel address space: every host mapping stays in place and only the 384 KiB NX64 window holds the driver's own code, data and stack. Driver code therefore reaches kernel memory and hardware directly. It has no user-mode transition, execution budget or address-space sandbox.

| Private application pages | Small Store window | Local program |
| --- | ---: | ---: |
| Table pool | 16 | 16 |
| Return and request stubs | 1 | 1 |
| Code, data and stack | 3 | 48 |
| Total at 4 KiB per page | 80 KiB | 260 KiB |

These are allocations while running. Shared runtime code, descriptors, compiler memory, temporary file buffers and UI state are additional. Close cancels the alarm, clears the private allocation and returns the pages. No EFI executable pages are reserved for downloaded programs.

The [runtime](runtime.h) runs one application slice on core 0. A one-shot interrupt uses the earlier of the engine deadline and a 250 µs quantum. Already-due work gets a turn before entry. A device interrupt returns through the normal foreground checkpoint. A terminal call or local window event gets an 8 ms execution budget and a Store callback gets 1 ms. The runtime samples the TSC around transitions. An interrupted slice consumes at most one quantum, even if a delayed interrupt arrives before the entry instruction runs. The 128-attempt limit also bounds retries. Interrupt delivery, virtualisation and machine firmware can cause overshoot. These budgets do not guarantee hard real-time behaviour. Installed drivers do not use this application runtime; they run to completion in ring 0 on the foreground turn.

The application returns through [a single gate](transition.S). Built-in callbacks remain in the host. [Installed Elapsed](window.h) receives a guest-only copy of the text and alarm interface. The host checks the response against the actual caller, length and grants before applying requests. [Local windows](local.h) publish printable text, progress, an optional alarm and eight state words. Their input events come from the existing local window queue. No host callback or app-supplied address is used as a service pointer.

## Test the boundary

From `source/native`, run `bash check.sh` for the host checks and `bash check-storage.sh` for the disposable UEFI test. The [VM program tests](../../tests/vm/nx64.h) check application privilege, memory permissions, faults, a looping program, an earlier timer and relaunch. The [VM driver checks](../../tests/vm/modules.h) build and install ring-0 driver examples, transfer through QEMU EDU, replace and unload them. [Compiler integration](../../tests/vm/nxcompile.h) builds a file in Notepad, launches it from the workspace and checks a C window against another running timer. The [media test](../../media/check.py) captures the desktop through normal keyboard actions.
