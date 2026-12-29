// No hardware dependencies, heap, queue or periodic tick. The caller owns
// each request. Fold deadlines into a single wake and probe each request once.
#ifndef NATIVE_ENGINE_H
#define NATIVE_ENGINE_H
#include <stdint.h>

typedef struct { uint64_t now,delay; } Engine;
static inline uint64_t remaining(uint64_t now,uint64_t cap,uint64_t due){
    if(!due)return cap;
    int64_t left=(int64_t)(due-now);
    if(left<=0)return 0;
    return (uint64_t)left<cap?(uint64_t)left:cap;
}
static inline void engine_due(Engine *e,uint64_t due){
    e->delay=remaining(e->now,e->delay,due);
}

// Positive results belong to the driver. Zero means pending. A completion
// observed at the timeout boundary wins. Only the owner can reclaim DMA.
enum { IO_FAILED=-1, IO_TIMEOUT=-2, IO_PENDING=0, IO_DONE=1 };
typedef int (*Probe)(void *);
static inline int engine_poll(Engine *e,Probe probe,void *ctx,uint64_t end){
    int status=probe(ctx);
    if(status)return status;
    if((int64_t)(end-e->now)<=0)return IO_TIMEOUT;
    if(end-e->now<e->delay)e->delay=end-e->now;
    return IO_PENDING;
}
#endif
