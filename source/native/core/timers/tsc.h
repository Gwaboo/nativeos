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
// The bootstrap has no verified interrupt vector. After the APIC starts,
// hardware waits lend the processor to the independent event handlers.
static void (*io_step)(void *,UINT64);
static void io_yield(void *owner,UINT64 deadline){
    if(io_step)io_step(owner,deadline);
    else __asm__ volatile("pause");
}
static void settle_for(UINT64 delta){
    UINT64 deadline=ticks()+delta;
    while((INT64)(deadline-ticks())>0)io_yield(NULL,deadline);
}
static void waitms(UINTN ms){settle_for(ticks_ms(ms));}

static UINT64 network_epoch;
UINT64 lab_time(void){return (ticks()-network_epoch)/(hz/1000);}
