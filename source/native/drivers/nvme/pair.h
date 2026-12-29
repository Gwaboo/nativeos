// Immutable handoff. Publish only after the controller accepts both rings.
#ifndef NATIVE_NVME_PAIR_H
#define NATIVE_NVME_PAIR_H
#include <stdint.h>
enum { NV_PAIR_DEPTH=16, NV_PAIR_READS=4, NV_PAIR_PAGES=2+NV_PAIR_READS, NV_PAIR_WORKERS=3 };
typedef struct {
    uint64_t dma; // Contiguous SQ, CQ and four data pages at +0, +4096, +8192 onwards.
    uint32_t ns;
    uint16_t qid;
    volatile uint32_t *submit,*complete;
    const volatile uint32_t *status;
} NvWorkerSetup;
#endif
