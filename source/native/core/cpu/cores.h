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
    unsigned v=src->seq;
    if(v&1)return 0;
    __asm__ volatile("":::"memory");
    *out=*src;
    __asm__ volatile("":::"memory");
    return v==src->seq;
}
// An SSH future keeps its own deadline and sequence. A cancelled command
// leaves no callback or pointer into the client stack.
static int await_worker(uint64_t now,uint64_t *until){
    if(!*until)*until=now+ticks_ms(100);
    // An unrelated IRQ may let us observe an acknowledgement early.
    // Keep this command's existing wake if the worker is still pending.
    else if(tick_before(now,command_wake.due))return 2;
    if(!tick_before(now,*until)){timer_cancel(&command_wake);return -2;}
    uint64_t due=now+ticks_us(100);
    timer_set(now,tick_before(due,*until)?due:*until,&command_wake);
    return 2;
}
int lab_speed_ack(uint32_t *state,uint64_t *until){
    state[2]=speed_confirmed(state[0]/100);
    if(state[2]!=4)return await_worker(ticks(),until);
    if(*until)timer_cancel(&command_wake);
    return 1;
}
// 0 reads a snapshot, 1..3 request a job, 4 stops. Core 0 stays in control.
int lab_core(unsigned k,unsigned op,uint64_t *v,uint64_t *ticket){
    if(k>3||op>JOB_STOP||(!k&&op))return 0;
    v[0]=loads[k];
    if(!k){v[1]=cpu_leaf(1,0).b>>24;return 1;}
    if(!speed_ready)return 0;
    Worker w={0};
    if(!worker_snapshot(k,&w))return await_worker(ticks(),ticket);
    volatile UINT32 *p=speed_pages[k-1],*command=p+JOB_REQUEST/4;
    v[1]=p[0x308/4];
    if(op&&!ticket[1]){
        if(op!=JOB_STOP&&(w.active||w.ack!=*command)){
            if(*ticket)timer_cancel(&command_wake);
            return -1;
        }
        UINT32 word=((*command+256)&~255u)|op;
        ticket[1]=word;
        *command=word;
        __asm__ volatile("mfence":::"memory");
    }
    if(op&&w.ack!=ticket[1])return await_worker(ticks(),ticket);
    if(*ticket)timer_cancel(&command_wake);
    v[2]=w.active;v[3]=w.last;v[4]=w.samples;v[5]=w.elapsed;
    v[6]=w.worst;v[7]=w.value;v[8]=hz;
    return 1;
}
#endif
