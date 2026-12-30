# Stage 3 · Native application loading

Press **F3**, type `app c` and press Enter. Choose **Run → Run x86-64** in Notepad. **Ten ticks** opens in a standard desktop window. Space pauses or resumes, Enter restarts and Esc closes it. The sample stays in Notepad for editing. To save the executable, use **Run → Build .nx64...** and choose a new path. Open the saved file in Files and confirm **Run**, or use `app run /workspace/Documents/Ticks.nx64` in Console.

The development image is experimental. Use trusted inputs in a disposable UEFI VM. Local NX64 programs, installed Store windows and installed drivers all run as trusted ring-0 kernel code in cloned kernel address spaces. QEMU tests cover application launch, mailbox replies, C windows and driver execution. A fault or loop in any of them can stop or corrupt the machine; these functional tests do not establish security against untrusted programs.

## What runs where

| Program | Entry | Lifetime |
| --- | --- | --- |
| Local NX64 | A flat x86-64 image built by [TinyCC](../../dev/tiny/README.md) | Return an integer to Console or Notepad, or request a window via [native.h](../../dev/tiny/include/native.h) |
| Installed Elapsed | The reviewed text section of a pinned ELF object | One cloned address space per window, including across updates or removal |
| Built-in Elapsed | Linked desktop code | Used when no package is installed |
| NAPP | Bounded [text interpreter](../napp.h) | Shares one local window slot with NX64 |
| [Installed PCI driver](../../drivers/modules/README.md) | Trusted ring-0 NX64 image using the NRD1 driver protocol | One instance per matched function until unload or shutdown |
| HDA filter | Signed [audio instructions](../../drivers/audio/README.md) | Matched to the installed driver and copied for a single preview |

The application loader has no path for general ELF, PE or kernel modules. Its entry points are local desktop actions. A stored file never starts just because the folder was opened. Local `.nx64` programs, installed Store windows and `driver load` images all execute at CPL0, so only use trusted code.

## Memory and scheduling

Each launch gets a cloned kernel address space built by [address.h](address.h) from the host's four-level tables. Every host mapping stays in place; only the fixed NX64 window holds the image's own code, data and stack. The original host tables are never modified. At boot the allocator sets aside the 49 identity pages that an image can remap (196 KiB). The other 47 pages between them remain available. Closing the program frees the cloned tables and the window pages.

| Cloned kernel pages | Small Store window | Local program |
| --- | ---: | ---: |
| Table pool | 4 | 4 |
| Code | 1 | 16 |
| Data | 1 | 16 |
| Stack | 1 | 16 |
| Total at 4 KiB per page | 28 KiB | 208 KiB |

These are allocations while running. Shared runtime code, descriptors, compiler memory, temporary file buffers and UI state are additional. Close cancels the alarm, clears the cloned space and returns the pages. No EFI executable pages are reserved for downloaded programs.

Applications and installed drivers use the same ring-0 runtime. The [runtime](runtime.h) calls the image through [transition.S](transition.S) on core 0 with interrupts enabled. There is no user-mode transition, time slice, execution budget or fault recovery. A long-running or faulty image runs until it returns and can stop or corrupt the machine, like any ring-0 kernel code.

## Mailboxes and replies

The host passes fixed mailbox addresses, never app-controlled pointers, and checks the reply after the image returns. [Installed Elapsed](window.h) receives the host's checked text and alarm callbacks in the ABI 1.0 mailbox. [Local windows](local.h) publish printable text, progress, an optional alarm and eight state words through the NW1 mailbox. Their input events come from the existing local window queue. The first event runs in the launching task; later events use the same key FIFO, alarm, render snapshot and close path as the interpreter.

## Test the boundary

From `source/native`, run `bash check.sh` for the host checks and `bash check-storage.sh` for the disposable UEFI test. The [VM program tests](../../tests/vm/nx64.h) check CPL0 execution, fresh per-launch data, the output mailbox and relaunch. The [VM driver checks](../../tests/vm/modules.h) build and install ring-0 driver examples, check registers on two emulated EDU devices, then replace and unload the drivers. [Compiler integration](../../tests/vm/nxcompile.h) builds a file in Notepad, launches it from the workspace and checks a C window against another running timer. The [media test](../../media/check.py) captures the desktop through normal keyboard actions.
