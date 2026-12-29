// Recover the firmware calendar fields from the same boot sample and
// elapsed whole seconds as the desktop and NTFS. No timezone conversion.
#ifndef NATIVE_CALENDAR_H
#define NATIVE_CALENDAR_H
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
uint64_t native_walltime(void){
    return wall_seconds(ticks());
}
static int wall_calendar(uint64_t now,EFI_TIME *out){
    if(!wall_valid||!hz)return 0;
    uint64_t seconds=wall_seconds(now);
    if(seconds<wall_epoch||seconds>=UINT64_C(253402300800))return 0; // year 10000

    // Invert wall_seed's March-based calendar. February ends the year,
    // so the final leap day belongs to the last block in each cycle.
    unsigned days=(unsigned)(seconds/86400)+719468;
    unsigned year=400*(days/146097);
    days%=146097;
    unsigned centuries=days/36524;
    if(centuries==4)centuries=3;
    days-=centuries*36524;
    year+=100*centuries+4*(days/1461);
    days%=1461;
    unsigned years=days/365;
    if(years==4)years=3;
    days-=years*365;
    year+=years;
    unsigned month=(5*days+2)/153;
    unsigned day=days-(153*month+2)/5+1;
    unsigned time=seconds%86400;
    *out=(EFI_TIME){.Year=year+(month>=10),.Month=month<10?month+3:month-9,.Day=day,
                    .Hour=time/3600,.Minute=time/60%60,.Second=time%60};
    return 1;
}
#endif
