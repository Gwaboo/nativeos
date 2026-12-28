static UINT64 ticks(void){
    UINT32 lo,hi;__asm__ volatile("rdtsc":"=a"(lo),"=d"(hi));
    return ((UINT64)hi<<32)|lo;
}
static UINT64 hz;
static void waitms(UINTN ms){
    UINT64 t=ticks();while(ticks()-t<hz*ms/1000)__asm__ volatile("pause");
}

static UINT64 network_epoch;
UINT64 lab_time(void){return (ticks()-network_epoch)/(hz/1000);}
