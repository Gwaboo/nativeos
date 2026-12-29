# Native • Phase 2 design

**Baseline** [Native 20.23, 00618c0](https://github.com/terrafirma2026/optiplex-lab/commit/00618c0e18e44ad1f759158fd4571859819e44b1)

**Status** Proposed interfaces with host-side tests. No changes to the running desktop, EFI image or release process.

## Compatibility with the 20.24 work in progress

The first design targeted 20.23. The additional desktop check uses a private snapshot of the 20.24 work in progress. It includes 59 modified and 16 untracked files at capture. All 318 source files matched byte for byte before the design edits. The separate GPU worktree remains independent. This snapshot is a development baseline, not a release.

The new `view_test.c` runs Elapsed through the existing `WindowView.body` interface and scene recorder on the host. It forces a pause after the heading, changes the app text from `0 s` to `1 s` and resumes the old frame. Both the interrupt and deadline cases produce the original uninterrupted drawing commands. Only the next frame sees the new label. This checks drawing behaviour. Start menu registration and on-device execution remain future work.

Three integration decisions follow from the snapshot.

1. Keep application dispatch in the outer `engine_dispatch()` after its power check. In 20.24, `desktop_service()` can start a resumable desktop task. Putting app dispatch in `desktop_tick()` could enter an app from inside `io_advance()`. Use the same eligibility predicate when calculating the next idle deadline.
2. Preserve the current renderer's integer body result. Zero pauses at `body_row` and one completes the body. Hold a host-owned, immutable view across pauses. A later publication must mark the following frame dirty. Quiesce outstanding views during power transitions.
3. Keep app operations separate from the filesystem and audio locks. A raw I/O step still owns only its ring. The new task-only path can coordinate child operations through `io_incoming`. Keep all of this behind the public C interface.

Before integrating, compare the then-current source against the snapshot, especially the overlapping changes to `ui/desktop/shell.h`, `ui/desktop/desktop.h` and `native.c`. Transfer only the reviewed design work. Do not replace active trees with this copy.

## The first milestone

Open **Elapsed** from Start. A small standard window displays the time since launch. It updates on a one-shot alarm, skips over late periods and leaves no pending alarm after close. Open Devices and see **Intel HD Audio • Detected** before playback touches hardware. Neither action needs a network connection.

This milestone tests both sides of the design. The desktop gives the app a window and a clock without exposing the framebuffer or APIC. A driver can declare which hardware it recognises without starting it. Both use the existing engine.

```text
                 Start menu       Files       Store
                     └──────────────┼───────────┘
                              app registry
                                    │
                     app host • public C interface
                  windows   time   files*   jobs*
                        └─────┬──────┴───────┘
                 Native 20.23 event engine
                  timers   I/O owners   IRQs
                              │
                 driver registry • private C interface
                   PCI functions   USB interfaces*
                              │
                            devices

    * Later extensions. The first proof only needs text and time.
```

**One package catalogue, separate roles.** The installer, updater and store can share a resolver. The app API has no driver registration calls. Enforcing this boundary against arbitrary code requires isolation, so the first fixtures are trusted and local. Compiler choice, download location and boot medium stay outside the app interface.

## Build order and acceptance gates

| Step | Deliverable | Evidence required before moving on |
|---|---|---|
| 2A | Two C contracts and a standalone host model | Compile the same app with GCC and Clang. Exercise the actual timer, I/O and DMA primitives. Compare HDA recognition with the current probe. |
| 2B | Built-in Elapsed using a host window adapter | Open two independent instances, minimise, restore, close with a pending alarm and reopen. Keep navigation IDs and shortcuts stable. No work queued after the last close. |
| 2C | Built-in Intel HDA inventory adapter | Devices and console agree. Inventory never starts playback. Same device selection and playback behaviour as 20.23. An unsupported device stays visible. |
| 2D | Registration and teardown under load | On VM and Dell, test burst input, active audio, network, file I/O and close during paint. Record callback lateness, worst turn, skipped periods, resident bytes and leaked handles against the unchanged build. |
| 3 | First independently built, trusted local app | Launch, stop and replace Elapsed from local storage with the same interface. The running EFI image and boot settings stay unchanged. |
| 4–8 | Packages, distribution and development tools | Follow the gates below. Each step must work with its network source unavailable. |

Only **2A** has a host proof here. A working loader, downloadable drivers, application isolation and a bootable live image are future work.

## What the proof established

| Host check | Result |
|---|---|
| GCC 15.2, x86-64 | 1,368-byte Elapsed object, including ELF overhead |
| Clang 21.1.8, x86-64 | 1,096-byte Elapsed object, including ELF overhead |
| Both objects | No undefined symbols or relocations. The host linker linked each into the test harness. |
| App model | ABI rejection, copied text, tick wrap, delayed delivery, replacement, close and stale generations |
| Existing I/O and DMA primitives | Independent owners advance. Duplicate ownership is rejected. Detached DMA drains before reuse. |
| Existing HDA probe | Same result for 5 PCI IDs × 3 class values × 256 revisions, plus a first-match ordering case |

All hardware inputs were simulated. Object sizes refer to these specific compiler builds. The current boot image does not contain this proof.

## Public C interface

The small header `native.h` and example `elapsed.c` are the proposed developer experience. The two exports are a pointer-free `native_app_info` record and a function called `native_app_step`. Metadata is checked before any call. The host supplies a read-only service table, an opaque instance handle, zeroed instance state aligned to 16 bytes and one event.

| Record | Draft size on x86-64 | Lifetime |
|---|---:|---|
| App metadata | 24 B | Immutable for one build |
| Services | 40 B | Owned by host, borrowed for the call |
| Event | 24 B | Borrowed for one call |
| Elapsed app state | 8 B | One allocation within the instance arena |
| Existing Native timer | 24 B | Host-owned until cancellation or delivery |

These are record sizes. Window storage, labels, code, stack, alignment, allocation bookkeeping and any security boundary cost additional memory.

**Binary contract.** Use the [x86-64 System V calling convention](https://gitlab.com/x86-psABIs/x86-64-ABI), little endian, natural alignment, freestanding code, 16-byte stack alignment at calls and no red zone. Preserve nonvolatile registers and FP controls. Assembly uses this same contract. Keep EFI calling conventions, compiler-specific structures and internal device pointers private. Version 1 starts at minor 0. Require matching major, sufficient minor, complete known prefixes, zero reserved fields and all required grants. Future minor versions append fields. Check the entire advertised range against its containing object before interpreting any record.

**Identity.** A stable package ID names an installed product. A particular build has a version and digest. Each launch receives a fresh nonzero instance handle with slot and generation. A host window gets its own handle. A device binding has a separate lifetime. Never derive these IDs from a menu position, disk path or PCI enumeration index. Retire a slot before its generation can repeat.

**First two calls.** `set_text` synchronously copies up to 96 bytes of printable ASCII into a host-owned label. The limit belongs to this first widget. The host clips the label within its standard window. `wake_at` replaces one outstanding alarm for this instance. No allocation per event. The host validates the current caller and its grants on every request. A failed call leaves the preceding valid state intact. Later services can extend the table after a measured use case.

**Time.** Deliver `N_OPEN`, `N_TIMER` and `N_CLOSE` on the main foreground turn. The host opens a standard window before `N_OPEN`. `now` and `due` are core-0 TSC ticks. Zero is a valid deadline. Use `timer_at_ticks` and `timer_cancel` in production so the existing alarm is reprogrammed. Intervals must be shorter than 2⁶³ ticks. Reject exactly half a wrap and treat a past deadline as ready for a later turn. Convert relative time once with the existing checked, round-up conversion. A timer event retains the original deadline and samples delivery time separately. No nanosecond latency guarantee.

**Foreground contract.** One ready instance receives one bounded event per eligible turn, in round-robin order. Use a ready list with one entry per runnable instance. A timer callback only sets its host-owned ready flag and original deadline. Replacement clears a superseded pending event. Never enter app code inside an IRQ, a timer callback, `io_advance`, a borrowed I/O stack or a paint callback. Near a command deadline defer the app, retaining its readiness. Include eligible ready work in `engine_delay` and recheck timers after the step. No extra periodic clock or idle scan. Keep explicit worker selection. A future job service will name the worker and pass a relative duration.

**Close.** Prioritise close over a queued timer. Reject new requests, cancel the alarm and invalidate queued deliveries. Send one final `N_CLOSE` to a responsive app with services closed. `N_FINISH` or an error returned from a step instead ends execution directly. Release all resources through host cleanup, even on failed open. Retain any referenced buffers and code until callbacks, frames and device work retire. Ignore stale generations. A cooperative callback that never returns cannot be rescued by a queued close.

### Integrating with the desktop

Keep the existing window frame, menus, scrolling, input and damage renderer. Adapt built-in windows first. Store app content in host-owned snapshots. Finish presenting a scene before freeing anything it references. Route new labels to the next scene if a frame is already in flight. A module never draws directly into the framebuffer.

The existing `APPS` count also defines navigation destinations, fixed arrays, iteration limits and a minimise bit mask. Add a runtime window registry behind the existing navigation routes. Preserve `nav_request` wire IDs and the current keyboard map. F5 already opens Settings. Give the editor a separate Run command when compiler support lands.

### Async I/O extension

Keep file access out of the first header. The next extension should return an opaque ticket or an immediate refusal. Reserve completion capacity before accepting work. Each accepted ticket has exactly one result or cancellation. A full queue returns busy before submission. The host owns completion records even if the app closes. A cancellation can end client interest while hardware continues draining. Reuse the existing file ownership and conflict checks across desktop, SSH, SFTP and future apps. A shared filesystem call still occupies its stack until it returns.

## Private driver interface

`driver.h` is source-level C for drivers linked into Native. Its revision can evolve independently of the public app ABI. `hda_rules.h` describes three existing Intel devices. Its activation callback is deliberately absent. This makes the draft inventory-only.

1. **Discover** once per topology change. Read cached device identity for matching. The present PCI inventory covers segment 0 and up to 128 entries. Report truncation before claiming a complete scan.
2. **Match** by bus-specific metadata. The PCI proof checks exact vendor/device plus masked class and revision. Keep display order separate from selection. Preserve current HDA first-match behaviour. For overlapping future rules, prefer an exact supported revision and reject unresolved ties. USB matches require an interface, alternate setting and connection generation. Never assume one driver per USB device.
3. **Claim** the device generation once. Validate resources and platform policy before activation. Existing RTL8168H BAR, revision and XID checks remain mandatory. Its XID probe can change decode state, so it belongs outside pure matching.
4. **Start** HDA only when requested. `ND_START` and `ND_QUIESCE` are requested once per transition. `ND_BUSY` means no request was accepted. `ND_PENDING` means the driver arranged an asynchronous completion tagged with the binding generation. A synchronous result completes immediately. Keep failed devices visible with a reason.
5. **Run** with the existing owner for each controller ring. A driver instance may manage several rings. The application never owns one. Keep direct transfer paths. Submit new work from the outer dispatcher, outside `io_advance`. Add no idle drivers to the work list.
6. **Quiesce** by refusing new requests, draining callbacks, stopping transfers and accounting for outstanding IRQs and DMA. A timeout alone cannot release pages. Keep unproven resources quarantined and the driver resident. Drivers stay linked during Phase 2. Boot-critical replacements activate on a later boot.

Device Manager reads a snapshot containing identity, candidate, binding generation, state and failure reason. Distinguish detected, starting, active, draining, failed and absent. Losing Ethernet link changes connectivity while the controller can remain active.

## Source integration map

Paths start at `source/native`. These are the next integration points. The proposal changes none of them.

| Area | Existing seams |
|---|---|
| Composition and foreground | `native.c`, `core/dispatch.h`, `core/reactor.h` |
| Clock and ownership | `core/timers/timer.h`, `core/timers/queue.h`, `core/work.h`, `core/task.h`, `core/dma.h` |
| Windows and routes | `ui/apps/catalog.h`, `ui/windows/navigation.h`, `ui/windows/manager.h`, `ui/desktop/shell.h`, `ui/input/progress.h` |
| Discovery and HDA | `platform/pci.h`, `drivers/audio/hda.h`, `drivers/audio/stream.h`, `ui/adapters/hardware.h` |
| Live startup and policy | `boot/entry.h`, `boot/provision.h`, `platform/optiplex.h`, `drivers/nvme/storage.h`, `filesystem/labdisk.h` |

## After the first window

### Phase 3 · Independent applications

Begin with a narrow [ELF64 relocatable object](https://gabi.xinuos.com/elf/02-eheader.html) profile for this exact fixture. The first acceptance case has no imports or relocations, two required exports and no runtime library. Validate architecture, declared lengths, section bounds, alignment, overlap, permissions, symbol types and entry range before execution. Set explicit size and memory limits. Reject unsupported features. A normal desktop executable is outside this profile. Expand the format only against real compiler fixtures.

Start with trusted, locally built code in a disposable VM. Current shared privilege means even a signed native app could fault, corrupt memory or spin indefinitely. Before general third-party execution, require separate address spaces, privilege separation, validated copies across that boundary, fault recovery and enforceable execution limits. Replace the in-process service calls with checked gateways at that boundary. Test a failing app without losing desktop, networking or other instances. The private driver table never crosses it. Dynamic driver loading has a separate gate for resource retirement and privilege review.

### Phase 4 · Offline package management

Use one resolver for local media, the installer, the updater and the future store. Each record carries stable ID, kind, version, architecture, ABI range, dependencies, required services, artifact length and digest. Include hardware matches for drivers and an activation policy. Keep firmware data, machine policy, applications, drivers and base images distinct. Metadata only describes candidates. The active driver revalidates hardware.

Install the first optional app under a versioned directory in `/workspace`. Store user documents and preferences separately. Validate the complete dependency plan, space and package before activation. Stage immutable files, flush and verify, then commit a generation record with integrity checks. On recovery select a complete valid generation. Avoid depending on atomic overwrite on FAT. Test unavailable storage, interrupted writes, conflicting dependencies, running-app updates and uninstall while preserving documents. Bind running instances to their original version until close.

### Phases 5–6 · Online distribution and store

Keep the existing main-branch mirror. It pushes source commits only. A separate tested-release job should publish versioned artifacts and authenticated catalogue metadata to [terrafirma2026/optiplex-lab](https://github.com/terrafirma2026/optiplex-lab) using [GitHub Releases](https://docs.github.com/en/rest/releases/assets). Keep app and driver publishing authority separate. Check authenticity, freshness and downgrade protection before activation using a reviewed [update framework](https://theupdateframework.io/docs/overview/). A repository directory listing is insufficient.

Bring up a network client independently of SSH provisioning. Resolve prefix, default route, DNS, TLS trust, clock validity and bounded downloads. Test an offline launch, an interrupted download, invalid metadata and a stale catalogue. The store displays cached information offline. Download only changed compatible artifacts. A newer ISO can be advertised without forcing installed users to download it.

### Phase 7 · Live or installed

The base image must reach the desktop offline. Bundle the supported display, input, storage and networking paths needed for bootstrap. Start from read-only media with a RAM workspace. Match local drivers first. Offer verified optional drivers from media or the network. Keep live additions in RAM unless the user explicitly chooses persistence. Boot-critical additions require the next boot.

Separate the boot source, installation target and writable workspace. The current Dell policy pins a specific NVMe layout and the installed menu expects Windows. A generic live image needs its own boot policy. Prove zero writes to internal disks during live operation. Installation requires an explicit target and review of the intended changes. Derive the machine profile only for that target, preserve unrelated partitions and create per-machine credentials separately. Keep SSH off until provisioned. Never distribute `Console.key`.

### Phase 8 · Native development

Ship TinyCC as an optional app when its output passes the same ABI, isolation and timing checks. Keep the compiler out of the boot image. A local edit, build and run cycle should replace the application alone. Keep the workstation compiler available for performance-sensitive builds.

## Reproduce the proof

From `source/native` on x86-64 Linux or WSL, run `bash design/check.sh`. Repeat with `CC=clang bash design/check.sh`. The portable bundle contains only the engine headers needed by these checks. In the full checkout with GNU-EFI headers installed, run `bash design/check.sh --parity`. Set `EFI_PREFIX` to the absolute dependency prefix if it differs from `/usr`.

The checks use the Linux host linker, address and undefined-behaviour sanitizers, and synthetic inputs. They exercise an instrumented app and the separately compiled freestanding object. The HDA parity test uses the actual cached-device probe in the full checkout. They measure neither on-device latency nor the RAM footprint of a future app host.

With the full 20.24 development checkout, use `bash design/check.sh --desktop` to include the HDA parity check, the original interrupted-body suite and the Elapsed view test. This option needs the matching UI sources, GNU-EFI headers and `tests/ui/body_test.c`. The portable archive intentionally omits unrelated in-progress UI and driver changes.
