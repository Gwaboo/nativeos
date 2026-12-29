static UINT64 ticks(void){
    UINT32 lo,hi;__asm__ volatile("rdtsc":"=a"(lo),"=d"(hi));
    return ((UINT64)hi<<32)|lo;
}
static UINT64 hz;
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
static void waitms(UINTN ms){settle_for(hz*ms/1000);}

static UINT64 network_epoch;
UINT64 lab_time(void){return (ticks()-network_epoch)/(hz/1000);}
