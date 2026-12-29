# Native execution engine

This is the design for post-boot execution. The migration table below separates the
rules implemented in this tree from the work still required in drivers. Early boot,
firmware runtime services and final power transitions have separate constraints.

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
3. In a resumable client, persist the ticket and yield after each pending
   result. Fold its delay into the next sleep decision, including any earlier
   device wake. Keep the original deadline. Consume or copy the completed data
   before another owner can submit. A compatibility caller can temporarily use
   `engine_join` to preserve a synchronous interface.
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

## Migration and acceptance

| Area | In this implementation | Remaining work |
| --- | --- | --- |
| Timers | Single queue implementation on all four CPUs, eight callbacks per turn, worker benchmark expiry and cancellation | Measure physical wake and dispatch latency under contention |
| Worker events | Explicit targets, monitored commands, reply interrupts and bounded recovery | Test physical MONITOR/MWAIT and x2APIC delivery on the Dell |
| NVMe | Split submit and one-step completion, one exclusive page, IRQ watchdog, quarantine on unverified retirement | Convert production filesystem clients to resume asynchronously. A failed controller currently stays offline until reboot |
| USB | DMA rings, interrupt wakeups, incremental attach and probe logic | Persist control and storage transaction state across turns, drain before slot reuse |
| Wi-Fi and audio | Device-specific service routines and deadline hints | Split firmware, command, codec and reset waits. Validate stream refill margins |
| Ethernet | Interrupt-driven receive when MSI is active | Convert remaining reset and register waits. Preserve fallback checks on hardware without interrupts |
| Desktop, SSH and files | Timed observations and worker requests can yield | Carry file cursors and operation results through UI, SFTP and volume adapters. Bound redraw and filesystem work |

The VM submits an NVMe sector read, runs independent work and then steps the
completion. Production block callers still use the synchronous join adapter.
During a join only independent USB rings and transport can progress. The
foreground may miss deadlines while that caller holds its state.

Keep synchronous adapters only while their caller owns stack-based state. Migrate
one vertical path at a time from submission to client completion. Keep the old
buffer pinned until all layers can yield. Test success, timeout, late completion,
disconnect, saturation, immediate rearm and lost wake before removing each adapter.
Do not call the full dispatcher recursively to simulate asynchronous I/O.

## Code map and checks

Paths are relative to `source/native`.

| Contract | Implementation | Verification |
| --- | --- | --- |
| Deadline order, fair batches, wrap and cancellation | `core/timers/queue.h`, `core/timers/timer.h` | `tests/timers/timer_test.c`, `tests/timers/alarm_test.c` |
| Worker-local scheduling and publication | `core/cpu/worker.c`, `core/cpu/speed.S`, `core/cpu/apclock.S` | `tests/cpu/worker_test.c` |
| Deadline fold, completion and quarantine | `core/engine.h`, `core/io.h`, `core/dma.h`, `drivers/nvme/storage.h` | `tests/timers/io_test.c` |
| IRQ delivery and independent device progress | `core/interrupts/irq.S`, `core/dispatch.h` | `tests/vm/boot.h`, `services/console/check.sh` |

On x86-64 the queue is 48 bytes, each timer 24 bytes and a DMA lease 16 bytes.
Worker queues, timer state and the FIR history fit in the existing 4 KiB startup
pages. The design adds no per-event heap allocation and no periodic scheduling tick.
