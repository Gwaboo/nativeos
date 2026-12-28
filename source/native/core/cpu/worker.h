// Shared layout in each secondary processor's private 4 KiB page. The
// command shares a monitored cache line with the speed request. The reply
// starts on a separate line, with one writer and a sequence counter.
#ifndef LAB_WORKER_H
#define LAB_WORKER_H
#include <stdint.h>
#define JOB_REQUEST 0x284
#define JOB_CLOCK 0x208
#define JOB_REPLY 0x340
#define JOB_BATCH 1024
enum { JOB_IDLE, JOB_PRNG, JOB_FILTER, JOB_BENCH, JOB_STOP };
typedef struct {
    uint32_t seq, ack, active, last, value, index;
    uint64_t started, elapsed, samples, worst, busy;
    uint32_t history[4];
} Worker;
_Static_assert(sizeof(Worker)==80,"worker layout");
#endif
