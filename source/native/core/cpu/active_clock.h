#ifndef LAB_ACTIVE_CLOCK_H
#define LAB_ACTIVE_CLOCK_H
#include <stdint.h>
typedef struct { uint64_t aperf,mperf; } ActiveClock;

// Both counters pause when halted. Their ratio therefore excludes sleep.
// Return zero for unavailable samples. Bound deltas before multiplying.
static uint32_t active_mhz(ActiveClock before,ActiveClock after,uint32_t ref_mhz){
    uint64_t a=after.aperf-before.aperf,m=after.mperf-before.mperf;
    if(!ref_mhz||ref_mhz>65535||!a||m<4096||
       a>UINT64_C(100000000000)||m>UINT64_C(100000000000))return 0;
    uint64_t mhz=(a*ref_mhz+m/2)/m;
    return mhz>=100&&mhz<=10000?(uint32_t)mhz:0;
}
#endif
