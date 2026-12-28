// x86-64 bounded jobs. The boot CPU assigns work to explicit core IDs.
#include "fir.h"
#ifndef WORKER_TEST
static inline uint64_t stamp(void){
    uint32_t lo,hi;
    __asm__ volatile("lfence;rdtsc;lfence":"=a"(lo),"=d"(hi)::"memory");
    return ((uint64_t)hi<<32)|lo;
}
#endif

static inline uint32_t next_sample(uint32_t x){
    x^=x<<13;x^=x>>17;return x^(x<<5);
}
static inline void process(Worker *w,WorkerPrivate *local,const Simd *simd){
    uint32_t x=w->value;
    if(w->active==JOB_FILTER){
        uint32_t p[JOB_BATCH+4] __attribute__((aligned(32)));
        for(unsigned i=0;i<4;i++)p[i]=local->history[i];
        for(unsigned i=0;i<JOB_BATCH;i++)p[i+4]=(w->index+257*(i+1))&65535;
        x+=(simd->verified&SIMD_SSE2)?fir_run(simd->selected,p):fir_scalar(p);
        w->index=p[JOB_BATCH+3];
        for(unsigned i=0;i<4;i++)local->history[i]=p[JOB_BATCH+i];
    }else{
        for(unsigned i=0;i<JOB_BATCH;i++)x=next_sample(x);
    }
    w->value=x;
    w->samples+=JOB_BATCH;
}
unsigned worker_step(uint8_t *page){
    Worker *w=(Worker *)(page+JOB_REPLY);
    WorkerPrivate *local=(WorkerPrivate *)(page+JOB_PRIVATE);
    uint32_t cmd=__atomic_load_n((uint32_t *)(page+JOB_REQUEST),__ATOMIC_ACQUIRE);
    if(cmd==w->ack&&!w->active)return 0;
    Worker *dest=w,copy=*w;
    w=&copy;
    if(cmd!=w->ack){
        unsigned mode=cmd&255;
        if(mode>=JOB_PRNG&&mode<=JOB_BENCH){
            w->active=w->last=mode;
            w->samples=w->worst=w->elapsed=w->index=0;
            if(mode==JOB_FILTER)for(unsigned i=0;i<4;i++)local->history[i]=0;
            w->value=mode==JOB_FILTER?0:1;
            w->started=stamp();
        }else if(w->active){
            w->active=0;
        }
        w->ack=cmd;
    }
    if(w->active){
        uint64_t prev=w->elapsed;
        process(w,local,(const Simd *)(page+JOB_SIMD));
        w->elapsed=stamp()-w->started;
        w->busy+=w->elapsed-prev;
        if(w->elapsed-prev>w->worst)w->worst=w->elapsed-prev;
        if(w->active==JOB_BENCH&&w->elapsed>=*(const uint64_t *)(page+JOB_CLOCK))
            w->active=0;
    }
    unsigned running=w->active;
    unsigned seq=dest->seq;
    __atomic_store_n(&dest->seq,seq+1,__ATOMIC_RELAXED);
    __asm__ volatile("":::"memory");
    // Keep the odd sequence visible until every result is published.
    w->seq=seq+1;
    *dest=*w;
    __atomic_store_n(&dest->seq,seq+2,__ATOMIC_RELEASE);
    return running;
}
