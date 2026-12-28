// Compare the old scalar loop and the linked RAM copy on warm buffers.
// Five alternating trials per size. Verification runs outside the timers.
extern void *__wrap_memcpy(void *,const void *,UINTN);
__attribute__((noinline,optimize("no-tree-vectorize","no-tree-loop-distribute-patterns")))
static void *byte_copy(void *dst,const void *src,UINTN n){
    UINT8 *d=dst;const UINT8 *s=src;
    for(UINTN i=0;i<n;i++)d[i]=s[i];
    return dst;
}
static int copy_report(Report *r){
    if(!policy.root||!hz){SAY("Requires verified WB memory and timer.");ENDL();return 0;}
    UINT64 base=pages_get(9,0);
    if(!base){SAY("No scratch pages.");ENDL();return 0;}
    UINT8 *src=(UINT8 *)(UINTN)base+3,*dst=src+16384+77;
    static const unsigned sizes[]={64,1500,4096,16384};
    int ok=1;
    SAY("Warm RAM copy | median ns per copy, 5 trials");ENDL();
    SAY("Bytes | scalar | SSE2");ENDL();
    for(unsigned k=0;k<4&&ok;k++){
        unsigned n=sizes[k],count=1048576/n;
        UINT64 times[2][5];
        for(unsigned trial=0;trial<5;trial++)for(unsigned t=0;t<2;t++){
            unsigned kind=t^(trial&1);
            void *(*fn)(void *,const void *,UINTN)=kind?__wrap_memcpy:byte_copy;
            for(unsigned j=0;j<n;j++)src[j]=(UINT8)(j+trial+t);
            zero(dst,n);
            fence();
            UINT64 start=ordered_time();
            for(unsigned i=0;i<count;i++){
                fn(dst,src,n);
                __asm__ volatile("":::"memory");
            }
            fence();
            UINT64 delta=ordered_time()-start;
            if(!eq(dst,src,n)||delta>hz/2)ok=0;
            unsigned i=trial;
            while(i&&times[kind][i-1]>delta){times[kind][i]=times[kind][i-1];i--;}
            times[kind][i]=delta;
        }
        if(ok){
            DEC(n);
            for(unsigned t=0;t<2;t++){SAY(" | ");latency_ns(r,latency_ps(times[t][2],count,hz));}
            ENDL();
        }
    }
    if(!pages_put(base)||!ok){SAY("FAIL copy verification");ENDL();return 0;}
    return 1;
}
