// The console sends only bounded job selectors. Each AP owns its counters.
// x86 aligned 32-bit stores publish a versioned snapshot for the BSP.
#ifndef LAB_CORES_H
#define LAB_CORES_H
static unsigned loads[4];
static int worker_snapshot(unsigned k,Worker *out){
    if(k<1||k>3||!speed_ready)return 0;
    volatile UINT32 *p=speed_pages[k-1];
    if(!p[0x300/4]||p[0x308/4]!=p[0x200/4])return 0;
    volatile Worker *src=(volatile Worker *)(p+JOB_REPLY/4);
    for(unsigned i=0;i<256;i++){
        unsigned v=src->seq;
        if(!(v&1)){
            __asm__ volatile("":::"memory");
            *out=*src;
            __asm__ volatile("":::"memory");
            if(v==src->seq)return 1;
        }
        __asm__ volatile("pause");
    }
    return 0;
}
// 0 reads a snapshot, 1..3 request a job, 4 stops. Core 0 stays in control.
int lab_core(unsigned k,unsigned op,uint64_t *v){
    if(k>3||op>JOB_STOP||(!k&&op))return 0;
    v[0]=loads[k];
    if(!k){v[1]=cpu_leaf(1,0).b>>24;return 1;}
    Worker w={0};
    if(!worker_snapshot(k,&w))return 0;
    volatile UINT32 *p=speed_pages[k-1],*command=p+JOB_REQUEST/4;
    v[1]=p[0x308/4];
    if(op){
        if(op!=JOB_STOP&&w.active)return -1;
        UINT32 word=((*command+256)&~255u)|op;
        *command=word;
        __asm__ volatile("mfence":::"memory");
        UINT64 start=ticks();
        for(;;){
            if(worker_snapshot(k,&w)&&w.ack==word)break;
            if(ticks()-start>hz/10)return -2;
            __asm__ volatile("pause");
        }
    }
    v[2]=w.active;v[3]=w.last;v[4]=w.samples;v[5]=w.elapsed;
    v[6]=w.worst;v[7]=w.value;v[8]=hz;
    return 1;
}
#endif
