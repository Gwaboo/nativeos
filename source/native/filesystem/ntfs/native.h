// Native bindings for the freestanding NTFS allocator and time provider.
void *nt_pages(unsigned n){return (void*)(UINTN)pages_get(n,0);}
void nt_release(void *p){pages_put((UINTN)p);}
uint64_t nt_walltime(void){
    EFI_TIME t={0};
    if(!RT||!RT->GetTime||EFI_ERROR(RT->GetTime(&t,NULL))||t.Year<1970||t.Year>9999||
       !t.Month||t.Month>12||!t.Day||t.Day>31)return 0;
    unsigned y=t.Year-(t.Month<=2),mo=t.Month>2?t.Month-3:t.Month+9;
    uint64_t days=y*365+y/4-y/100+y/400+(153*mo+2)/5+t.Day-1-719468;
    return days*86400+t.Hour*3600+t.Minute*60+t.Second;
}
