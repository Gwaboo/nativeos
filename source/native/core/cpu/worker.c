// Freestanding 32-bit code for an AP. No OS, shared runtime, global
// pointers or floating-point state. Return after every bounded block so
// stop and speed requests can be handled even for continuous workloads.
#include "worker.h"
#ifndef WORKER_TEST
static inline uint64_t stamp(void){
    uint32_t lo,hi;
    __asm__ volatile("lfence;rdtsc;lfence":"=a"(lo),"=d"(hi)::"memory");
    return ((uint64_t)hi<<32)|lo;
}
#define ENTRY __attribute__((section(".entry"),regparm(1)))
#else
#define ENTRY
#endif

static inline uint32_t next_sample(uint32_t x){
    x^=x<<13;x^=x>>17;return x^(x<<5);
}
static inline void process(Worker *w,WorkerPrivate *local){
    uint32_t x=w->value;
    if(w->active==JOB_FILTER){
        // Five-tap low-pass FIR on a generated 16-bit sawtooth.
        uint32_t a=local->history[0],b=local->history[1],c=local->history[2],d=local->history[3];
        uint32_t phase=w->index;
        for(unsigned i=0;i<JOB_BATCH;i++){
            phase=(phase+257)&65535;
            x+=(a+4*b+6*c+4*d+phase)>>4;
            a=b;b=c;c=d;d=phase;
        }
        w->index=phase;
        local->history[0]=a;local->history[1]=b;local->history[2]=c;local->history[3]=d;
    }else{
        for(unsigned i=0;i<JOB_BATCH;i++)x=next_sample(x);
    }
    w->value=x;
    w->samples+=JOB_BATCH;
}
ENTRY unsigned worker_step(uint8_t *page){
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
        process(w,local);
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
