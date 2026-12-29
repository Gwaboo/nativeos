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
static int await_worker(uint64_t *until){
    uint64_t now=ticks();
    if(!*until)*until=now+hz/10;
    if(now>=*until)return -2;
    command_due=now+hz/10000;
    if(command_due>*until)command_due=*until;
    return 2;
}
int lab_speed_ack(uint32_t *state,uint64_t *until){
    state[2]=speed_confirmed(state[0]/100);
    return state[2]==4?1:await_worker(until);
}
// 0 reads a snapshot, 1..3 request a job, 4 stops. Core 0 stays in control.
int lab_core(unsigned k,unsigned op,uint64_t *v,uint64_t *ticket){
    if(k>3||op>JOB_STOP||(!k&&op))return 0;
    v[0]=loads[k];
    if(!k){v[1]=cpu_leaf(1,0).b>>24;return 1;}
    if(!speed_ready)return 0;
    Worker w={0};
    if(!worker_snapshot(k,&w))return await_worker(ticket);
    volatile UINT32 *p=speed_pages[k-1],*command=p+JOB_REQUEST/4;
    v[1]=p[0x308/4];
    if(op&&!ticket[1]){
        if(op!=JOB_STOP&&(w.active||w.ack!=*command))return -1;
        UINT32 word=((*command+256)&~255u)|op;
        ticket[1]=word;
        *command=word;
        __asm__ volatile("mfence":::"memory");
    }
    if(op&&w.ack!=ticket[1])return await_worker(ticket);
    v[2]=w.active;v[3]=w.last;v[4]=w.samples;v[5]=w.elapsed;
    v[6]=w.worst;v[7]=w.value;v[8]=hz;
    return 1;
}
#endif
