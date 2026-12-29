// Native bindings for the freestanding NTFS allocator and time provider.
void *nt_pages(unsigned n){return (void*)(UINTN)pages_get(n,0);}
void nt_release(void *p){pages_put((UINTN)p);}
// One pre-handoff sample shared by the desktop and NTFS. Runtime GetTime
// swaps the IDT with interrupts masked, so keep it out of file operations.
static uint64_t wall_epoch,wall_tick;
static int wall_valid;
static int wall_seed(EFI_TIME t,uint64_t tick){
    static const UINT8 days_in_month[]={31,28,31,30,31,30,31,31,30,31,30,31};
    if(t.Year<1970||t.Year>9999||!t.Month||t.Month>12||!t.Day||
       t.Hour>23||t.Minute>59||t.Second>59)return 0;
    int leap=t.Month==2&&!(t.Year%4)&&(t.Year%100||!(t.Year%400));
    if(t.Day>days_in_month[t.Month-1]+leap)return 0;
    unsigned y=t.Year-(t.Month<=2),mo=t.Month>2?t.Month-3:t.Month+9;
    uint64_t days=y*365+y/4-y/100+y/400+(153*mo+2)/5+t.Day-1-719468;
    wall_epoch=days*86400+t.Hour*3600+t.Minute*60+t.Second;
    wall_tick=tick;
    wall_valid=1;
    return 1;
}
static inline uint64_t wall_seconds(uint64_t now){
    return wall_valid&&hz?wall_epoch+(now-wall_tick)/hz:0;
}
uint64_t nt_walltime(void){
    return wall_seconds(ticks());
}
