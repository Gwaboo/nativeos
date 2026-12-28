#ifndef NATIVE_ORDERED_H
#define NATIVE_ORDERED_H
#include <stdint.h>
// Measurement boundaries on both boot and worker CPUs. Ordinary ticks remain unfenced.
static inline uint64_t ordered_time(void){
    uint32_t a,d;
    __asm__ volatile("lfence; rdtsc; lfence":"=a"(a),"=d"(d)::"memory");
    return ((uint64_t)d<<32)|a;
}
#endif
