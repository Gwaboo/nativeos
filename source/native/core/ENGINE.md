# Native execution engine

Native runs one cooperative event loop per online core. Core 0 shares a single
wait path across drivers. Each worker receives work only from explicit commands.
The table below lists what can run during a device wait and what remains serialized.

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
2. Probe the completion state for notified devices and outstanding watchdogs.
   Acknowledge descriptors only after the owner has captured the result. Give
   each ready owner one bounded service turn before revisiting a busy owner.
3. Advance input, transport and application continuations. Batch display changes.
   A worker processes at most one 1,024-sample batch before checking control and
   time again. Stop and control requests take precedence over another batch.
4. Recheck runnable work. A ready continuation, pending IRQ, ready descriptor or
   expired deadline prevents sleep. Otherwise arm the earliest local deadline.
   The boot core checks again with maskable interrupts disabled before STI/HLT.
   A worker checks the command, speed word and timer count on its monitored
   line again before MWAIT. Without MONITOR it uses the existing PAUSE path.
   An unrelated wake never moves a deadline.

The fixed sequence avoids a general task scheduler. The local timer IRQ can
preempt a device IRQ. Device and worker notification handlers only latch work,
count and acknowledge interrupts. Foreground callbacks are cooperative. They
must return after one step, take no blocking lock and never enter a nested
dispatcher. Eight calls leave room for all current boot-core timers plus
concurrent completions. One slow callback can still delay other work.
The first due tick remains the scheduling target under overload. Equal deadlines
are FIFO. Periodic users skip missed periods or explicitly choose a new interval.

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
the same workload. Keep instrumentation outside the release IRQ path. A host
benchmark with simulated registers cannot establish a physical interrupt bound.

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
| Ethernet | The console can lend TCP processing when no receive buffer is borrowed | Hardware without MSI uses timed readiness checks |
| Desktop and files | Collect input and chart samples. Coalesce redraw and volume requests | File APIs, desktop actions and the SSH command executor remain serialized |

The filesystem and desktop can still delay one another. A parked operation lets
independent events run, but a second file command waits for the first. CPU-only
work between waits runs cooperatively. Early storage startup and APIC delivery
checks precede reliable interrupt sleep. They use polling, as do workers without
MONITOR/MWAIT. Entropy acquisition uses bounded RDSEED retries. This design
does not promise zero blocking or a hard upper bound on interrupt latency.

## Code map and checks

Paths are relative to `source/native`.

| Contract | Implementation | Verification |
| --- | --- | --- |
| Deadline order, fair batches, wrap and cancellation | `core/timers/queue.h`, `core/timers/timer.h` | `tests/timers/timer_test.c`, `tests/timers/alarm_test.c` |
| Worker-local scheduling and publication | `core/cpu/worker.c`, `core/cpu/speed.S`, `core/cpu/apclock.S` | `tests/cpu/worker_test.c` |
| Deadline fold, completion and quarantine | `core/engine.h`, `core/io.h`, `core/dma.h`, `drivers/nvme/storage.h` | `tests/timers/io_test.c` |
| Call suspension and stack lifetime | `core/continuation.h`, `core/reactor.h`, `boot/stack.S` | `tests/vm/boot.h`, `services/console/check-dual.sh` |
| IRQ delivery and independent device progress | `core/interrupts/irq.S`, `core/dispatch.h` | `tests/vm/boot.h`, `services/console/check.sh` |

On x86-64 the queue is 48 bytes, each timer 24 bytes and a DMA lease 16 bytes.
Worker queues, timer state and the FIR history fit in the existing 4 KiB startup
pages. The design adds no per-event heap allocation and no periodic scheduling tick.
