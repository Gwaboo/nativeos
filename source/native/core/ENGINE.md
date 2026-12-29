# Native execution engine

Native runs one cooperative event loop per online core. Core 0 shares a single
wait path across drivers. Each worker receives work only from explicit commands.
Timers, networking, DMA, live charts and local editing can continue while a
driver owns a request. Another request for the same resource waits its turn.

## Ownership

Each online CPU owns one foreground loop, one ordered timer queue and one local
alarm. Only that CPU changes its list or programs its alarm. The firmware starts
the existing four-processor configuration. An offline worker stays unavailable.
The caller names a worker explicitly. The engine never moves jobs between cores.

Core 0 owns devices, DMA rings, transport, files and UI state. Workers own their
private job state and accept bounded commands through their existing mailboxes.
A callback runs on the CPU which queued it. A remote producer publishes a command.
The destination validates it and schedules locally. Avoid comparing absolute TSC
values between CPUs. Pass relative durations or a command with local timing rules.

## One foreground turn

1. Observe pending work and sample the local TSC. Take the earliest due timers in
   stable order, up to eight. A callback may cancel a peer or rearm itself. Work
   submitted during dispatch is eligible on the next turn. An overdue head prevents
   sleep. A large due list cannot consume an entire series of turns by recursion.
   A batch that releases a wake-only timer returns control to its owner before
   a redraw. This decision uses the current batch result. The separate sleep
   latch may still be set if a received packet bypassed the previous wait.
2. Probe the completion state for notified devices and outstanding watchdogs.
   Acknowledge descriptors only after the owner has captured the result. Give
   each ready owner one bounded service turn before revisiting a busy owner.
3. Advance input, transport and application continuations. Batch display changes.
   If a command timer wakes during dispatch or reaches the head and expires
   during device or desktop work, the executor can resume its owner once
   before the next direct transport turn. This extra poll is bounded so that
   a chain of short timers cannot starve packet processing. An immediate
   handoff consumes the wake latch. A deferred one keeps it until the next
   idle check.
   A worker processes at most one 1,024-sample batch before checking control and
   time again. Stop and control requests take precedence over another batch.
4. Recheck runnable work. A ready continuation, pending IRQ, ready descriptor or
   expired deadline prevents sleep. Otherwise arm the earliest local deadline.
   The boot core checks again with maskable interrupts disabled before STI/HLT.
   Each worker rechecks the command, speed word and timer count before MWAIT.
   Without MONITOR, it rechecks with interrupts disabled and uses STI/HLT.
   The boot CPU sends a targeted IPI after publishing a command to a halted
   worker. One group IPI wakes the workers for a shared speed change.
   An unrelated wake never moves a deadline.

The fixed sequence avoids a general task scheduler. The local timer IRQ can
preempt a device IRQ. Device and worker notification handlers only latch work,
count and acknowledge interrupts. Foreground callbacks are cooperative. They
must return after one step, take no blocking lock and never enter a nested
dispatcher. Eight calls leave room for all current boot-core timers plus
concurrent completions. One slow callback can still delay other work.
The first due tick remains the scheduling target under overload. Equal deadlines
are FIFO. Periodic users skip missed periods or explicitly choose a new interval.

## Startup and idle

Native uses the [CPUID.15H clock ratio](https://cdrdv2-public.intel.com/874240/325462-090-sdm-vol-1-2abcd-3abcd-4.pdf#page=497)
when the CPU also reports a valid crystal frequency. Otherwise it measures
the rate once using a 50 ms UEFI stall before handoff. After handoff the first
local alarm or timer calibration overlaps device discovery and the first frame.
Core 0 verifies interrupt delivery before storage startup, independently of
worker availability. It enables NVMe notifications after queue creation,
before reading the volumes. The APs start work while core 0 verifies delivery
of their test alarms.

## Event delivery

An IRQ is a hint. The completion ring, request state or published reply is the
source of truth. Two interrupts may coalesce. One interrupt may cover many
completions. Consume only the owner's bounded share, then leave remaining work
runnable. A stale or duplicate notification is harmless. Do not allocate,
format text, run callbacks or free a DMA buffer in an interrupt handler.

For each worker the boot CPU is the only command writer. It publishes a sequence
and an operation to the monitored cache line. The worker writes its result under
the existing odd/even sequence protocol, publishes the acknowledgement and
signals core 0. A reader validates both sequence reads and the command identity.
One job may be live on a worker. Busy submissions return busy. Stop supersedes
a job. A reply wake can be lost or coalesced, so the caller keeps the original
100 ms timeout and checks the reply before declaring failure. Until the first
worker interrupt, a 100 µs timer checks progress. If the reader sees a partially
published snapshot it also retries after 100 µs. A later check never postpones
an earlier wake. The SSH command `irq` reports worker reply interrupts separately
from per-core timer interrupts. Lateness counters currently cover core 0.

## Adding a driver

1. Keep a persistent request record in the owning driver. The caller retains
   the ticket. Reserve the slot before notifying the device. If no slot is free,
   decline without modifying its descriptor or buffer.
2. Implement one `IoStep` function taking a context and an `Engine *`. Its
   input is the local TSC sample and the current maximum delay. Check readiness
   once. Return `IO_PENDING` after shortening the delay to any earlier timeout
   or retry. Return `IO_DONE`, `IO_TIMEOUT` or `IO_FAILED` for a final result.
3. For a driver with a ticket, call `io_await` after submission. For a simple
   ready flag use `io_probe` with an absolute deadline. `io_register` performs
   one volatile read before calculating any timeout. `io_delay` represents an
   unconditional settling interval. Keep each context live through completion.
   A pending call suspends its caller until the engine returns a final result.
4. Use the same step for normal completion, missed-interrupt recovery and
   timeout. Never reissue an operation to check progress. Keep driver probes
   free of recursive calls to the desktop, transport client or filesystem.

The NVMe reference path uses one active command. A 10 ms interrupt watchdog
bounds each of the first three waits. If needed the same completion is checked
at 20 µs intervals within a two-second deadline. A real completion at the
boundary wins. Those values are controller recovery settings, independent of
timer resolution.

## DMA transactions

Only the foreground device owner transitions a request. Store its identity,
buffer lease and deadline in persistent owner storage before ringing the doorbell.
A request with an outstanding lease cannot be submitted again. A pending result
returns control to the engine. Other clients may continue. Only the owner may
consume a completion. Match controller, queue, hardware tag and phase, then check
the software generation before routing a result. Generation alone cannot
distinguish reused hardware tags. Drain or fence the old hardware queue first.

| State | Observation | Action |
| --- | --- | --- |
| Free | Accepted submission | Take the lease, assign a generation and enter pending |
| Pending | Matching completion including at the deadline | Capture result, retire descriptor, release lease, deliver once |
| Pending | Timeout, cancellation or removal | Report once, hold lease and start a bounded abort or reset |
| Draining | Matching late completion or proven quiescence | Release without a second result |
| Draining | Recovery fails | Quarantine the storage and disable further submissions |
| Any | Wrong generation or duplicate | Ignore for this request |

Probe for real completion first on a timeout turn. Cancellation is serialized
with that probe. After cancellation wins, late success cannot replace it. The
client may drop its continuation after the terminal result. The driver retains
all device-visible storage until retirement. On disconnect detach client state.
Never retry a write solely because its interrupt was missed. On hot unplug stop
admission, invalidate handles, drain and retire before reusing the slot.

## Time and cost

Use 64-bit local TSC deadlines less than half a counter range away. Round relative
durations upward once. Zero is a valid queued timestamp. The older deadline fold
reserves zero for absent external hints. Count callback lateness at dispatch.
For each new driver choose a service limit from ring capacity and measured cost.
For a stream, remaining buffered frames divided by sample rate gives the time to
underrun. Subtract measured worst service and wake latency plus a safety margin.
If slack is exhausted, report the overrun and service or recover immediately.
The scheduler cannot guarantee uninterrupted execution.

Measure on the target with idle, sustained traffic, storage and audio separately
and together. Record requested tick, interrupt count, dispatch tick and completion
tick. Compare median, p99, maximum, skipped periods, underruns and timeouts against
the same workload. A host benchmark with simulated registers cannot establish
a physical interrupt bound.

The SSH command `irq latency` requests 100 µs timer intervals for 100 ms.
It reports the median, p99 and maximum in TSC ticks and nanoseconds. During
`io test` the same probe runs alongside NVMe, USB and desktop work. Both use
the first 1,000 qualifying wakes at most and share the existing jitter buffer.
The mixed test disarms its sampling alarm when the buffer fills, while
the read workload continues. The separate `irq` maximum labels the first
callback to set the current lateness record. This identifies the affected
callback. It cannot identify the source of the delay.

Core 0 timestamps the first local timer interrupt in each halt window after
checking the measurement flag and saving two registers. The second timestamp
comes immediately after the foreground resumes and checks the sample flag
with interrupts masked. The interval includes instrumentation, interrupt
acknowledgement, return and any intervening handler work. A timer that
preempts a device handler during wake also counts. The interval excludes
time before vector entry, including delivery and CPU wake latency. A pure
device wake contributes no sample. Outside a measurement the handler skips
the TSC read. Use `jitter` separately for deadline-to-observation lateness.
It converts the 1, 10 and 100 microsecond thresholds to ticks independently
at the start of each window. The 100 microsecond threshold matches the period
even when the clock has a fractional number of ticks per microsecond.

## How a pending call resumes

A ready request returns directly. A pending request leaves a small record on
the caller's stack. Core 0 switches to one 32 KiB stack reserved at startup.
The switch saves six SysV callee-saved registers and the stack pointer. The
foreground stack, DMA buffers and pinned console future stay in place. All code
on this path uses the same floating-point control mode. Interrupt handlers do
not switch tasks. A stack marker is checked before the caller resumes.

Each turn samples the TSC, probes the active request once and dispatches due
timers even if the request just completed. If work remains, the engine services
independent events and combines the next retry, device watchdogs and timer
queue head into a one-shot wake. A pending IRQ or batch of ready USB events
keeps the core runnable. Only the active owner consumes its completion ring.
Callbacks must never start a second wait. The dispatcher rejects nested parking.

| Area | During a wait | Limit |
| --- | --- | --- |
| Timer queues | Up to eight due callbacks per turn on each CPU | Measure wake and dispatch latency on the physical Dell |
| Workers | Explicit core selection, local alarms and reply interrupts | A missing reply still needs a bounded timeout |
| NVMe | One submitted command holds the shared data page | An unverified retirement quarantines the page until reboot |
| USB | Drain up to 32 events per host and preserve remaining work. The active host also routes unrelated events | A timed-out transfer retires its branch. Only confirmed Disable Slot releases its pages |
| HD Audio | Capture DMA and stop completed streams during storage, xHCI and radio requests | Route changes return to foreground control |
| Wi-Fi | Collect beacons and acknowledgements during storage and xHCI requests | Keep a pending station transition on its RX page until control resumes |
| Ethernet | Service the next TCP deadline and ready packets. Enable TX interrupts while waiting for a descriptor | A missing TX wake or NIC without MSI gets a 100 µs retry |
| Desktop | Handle up to eight safe events in order and draw one frame from cached state | An action needing a device, file or command at the head of the queue defers later input |
| Files | Limit SFTP transfers to 32 KiB per turn and FAT seeks to 128 clusters per step. Give other work a turn after eight listing steps | A single filesystem call owns the stack until it returns |
| Read-only checks | Return to the SSH executor after a paired NVMe/USB read or a bounded exFAT audit step | The audit pins one mount and aborts on removal |

Continuous ready traffic also needs a service turn. Native reuses the NVMe
generation and USB storage command tag to run independent work every eight
operations, even when no request parks. A Wi-Fi command yields every 32
received notifications. Keyboard repeat tracks the earliest active deadline.
When the entropy source is busy, the console retains completed words and
retries on a timer for up to 10 ms. Failure leaves the listener disabled.

The desktop and the console own separate file and directory handles. Each
remote write validates the remaining range before writing a chunk. At chunk
boundaries the desktop can open unrelated files and directories on the same
FAT volume. Object locks protect aliases and active writers. The NTFS adapter
reserves each busy volume for one client. Eject, hot removal and shutdown
check both owners. Disconnect drops the remote handles.

The exFAT audit reads up to 64 bitmap sectors at a time. A walk keeps the
current chain, parent path, allocation bits and directory cursor across
turns. The final scan checks up to 1,024 words per turn. Failure, disconnect
and completion release the cursor. Partial scans never report orphan counts.
NTFS listings stop at one candidate or eight filtered names. Both clients
can resume after a skipped entry. The pinned libntfs build resumes at the
correct bit within the directory index bitmap byte.

With Realtek MSI active, a clear interrupt status and an empty receive ring
allow timer-only turns to skip link register reads. Each turn still checks
both DMA cursors and the network interrupt count. A blocked transmitter, new
packet, interrupt or expired deadline ends this shortcut. The deadline is
bounded by the lease deadline and the next PHY check. A network event
requires an interrupt status read, including the link change bit. With MSI
the link speed register is sampled at most 100 ms apart even in continuous
traffic. Unrelated timer wakes cannot postpone this check.

The desktop processes at most eight input events per turn. Queued events
keep the foreground runnable. USB topology changes advance a revision,
so polling for UI changes no longer traverses all hosts. Before drawing or
resuming a frame, the desktop snapshots the interrupt counters and checks
the earliest queued deadline. A deadline that already passed defers the
slice. The renderer checks for interrupts between construction steps, including
each icon, window frame and window body. During presentation it checks after
each strip of up to 256 pixels and at the end of a row. On a change it saves
the region, row and column, returns to the dispatcher and later resumes the
same two immutable scene lists. New invalidations carry over to the next frame.
When a suspended UI action resumes, it can discard unsubmitted preparation
before modifying window order. A frame already submitting pixels must finish.
The front list changes only after the last row. The menu and initial boot frames
still run in a single pass. An unfinished desktop frame prevents idle sleep.

## Remaining limits

A parked call keeps its stack and its device buffers. Another filesystem or
control operation must wait for it to return. Operations that stay in CPU code
between checkpoints run cooperatively. If the first interrupt has not arrived,
core 0 checks for it for up to 100 ms. Without a verified alarm the engine
continues servicing events and uses PAUSE instead of halting. Hardware
recovery can require timed probes even with a reliable alarm. Neither callback
latency nor time to completion has a hard real-time guarantee.

## Code map and checks

Paths are relative to `source/native`.

| Contract | Implementation | Verification |
| --- | --- | --- |
| Deadline order, fair batches, wrap and cancellation | `core/timers/queue.h`, `core/timers/timer.h` | `tests/timers/timer_test.c`, `tests/timers/alarm_test.c` |
| Worker-local scheduling and publication | `core/cpu/worker.c`, `core/cpu/speed.S`, `core/cpu/mailbox.h` | `tests/cpu/worker_test.c`, `tests/cpu/mailbox_test.c` |
| Deadline fold, completion and quarantine | `core/engine.h`, `core/io.h`, `core/dma.h`, `drivers/nvme/storage.h` | `tests/timers/io_test.c` |
| Call suspension and stack lifetime | `core/continuation.h`, `core/reactor.h`, `boot/stack.S` | `tests/vm/boot.h`, `services/console/check-dual.sh` |
| IRQ delivery and independent device progress | `core/interrupts/irq.S`, `core/dispatch.h` | `tests/vm/boot.h`, `services/console/check.sh` |
| Input during storage waits | `ui/input/progress.h`, `ui/desktop/shell.h` | `tests/ui/progress_test.c`, `tests/vm/boot.h` |
| TCP wake and file batching | `drivers/ethernet/events.h`, `services/console/src/` | `tests/network/ring_test.c`, `services/console/check-dual.sh` |

On x86-64 the queue is 48 bytes, each timer 24 bytes and a DMA lease 16 bytes.
Worker queues, timer state and the FIR history fit in the existing 4 KiB startup
pages. The design adds no per-event heap allocation and no periodic scheduling tick.
