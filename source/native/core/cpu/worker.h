// Shared layout in each secondary processor's private 4 KiB page. The
// command shares a monitored cache line with the speed request. The reply
// starts on a separate line, with one writer and a sequence counter.
#ifndef LAB_WORKER_H
#define LAB_WORKER_H
#include <stdint.h>
#include "../memory/lines.h"
#include "../timers/queue.h"
#define JOB_REQUEST 0x284
#define JOB_CLOCK 0x208
#define JOB_REPLY 0x340
#define JOB_PRIVATE (JOB_REPLY+CACHE_LINE)
#define JOB_BATCH 1024
enum { JOB_IDLE, JOB_PRNG, JOB_FILTER, JOB_BENCH, JOB_STOP };
typedef struct {
    uint32_t seq, ack, active, last, value, index;
    uint64_t started, elapsed, samples, worst, busy;
} Worker;
// The queue and FIR history have one writer and stay in the private page.
typedef struct {
    uint32_t history[4];
    TimerQueue queue;
    NativeTimer stop;
    uint64_t alarm;
    uint32_t irq,expired;
} WorkerPrivate;
_Static_assert(sizeof(Worker)==CACHE_LINE && JOB_REPLY%CACHE_LINE==0,"one reply line");
_Static_assert(JOB_REQUEST/CACHE_LINE==0x280/CACHE_LINE &&
               JOB_REPLY/CACHE_LINE>0x300/CACHE_LINE,"mailbox separation");
_Static_assert(JOB_PRIVATE+sizeof(WorkerPrivate)<=0x400,"worker code overlap");
#endif
