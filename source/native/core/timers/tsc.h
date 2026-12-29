static UINT64 ticks(void){
    UINT32 lo,hi;__asm__ volatile("rdtsc":"=a"(lo),"=d"(hi));
    return ((UINT64)hi<<32)|lo;
}
#include "units.h"
static UINT64 hz;
static inline UINT64 ticks_ns(UINT64 n){return ticks_for(hz,n,1000000000);}
static inline UINT64 ticks_us(UINT64 n){return ticks_for(hz,n,1000000);}
static inline UINT64 ticks_ms(UINT64 n){return ticks_for(hz,n,1000);}
static inline UINT64 ticks_seconds(UINT64 n){return ticks_for(hz,n,1);}
static UINT64 network_epoch;
UINT64 lab_time(void){return (ticks()-network_epoch)/(hz/1000);}
