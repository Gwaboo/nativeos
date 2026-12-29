#ifndef NATIVE_GPU_TIMING_H
#define NATIVE_GPU_TIMING_H
#include <stdint.h>
// Absolute pixel/line coordinates, clock in kHz. Flags 0 and 1 denote
// positive horizontal and vertical polarity respectively. Progressive only.
typedef struct {
    unsigned width,height,clock_khz,htotal,hsync_start,hsync_end;
    unsigned vtotal,vsync_start,vsync_end,flags;
} GpuTiming;
typedef struct {unsigned count;GpuTiming mode[48];} GpuTimings;
static inline unsigned timing_millihz(const GpuTiming *t){
    uint64_t total=(uint64_t)t->htotal*t->vtotal;
    if(!total)return 0;
    uint64_t rate=((uint64_t)t->clock_khz*1000000+total/2)/total;
    return rate>UINT32_MAX?0:(unsigned)rate;
}
#endif
