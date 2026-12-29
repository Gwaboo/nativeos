// One foreground owner per hardware slot. The descriptor and DMA buffer
// outlive a detached caller. A software ticket never replaces tag checks.
#ifndef NATIVE_DMA_H
#define NATIVE_DMA_H
#include "engine.h"
enum { DMA_FREE, DMA_ACTIVE, DMA_DRAINING };
typedef struct {
    uint64_t end;
    uint32_t generation,state;
} DmaLease;
static inline uint32_t dma_begin(DmaLease *d,uint64_t end){
    if(d->state!=DMA_FREE)return 0;
    if(!++d->generation)d->generation++;
    d->end=end;d->state=DMA_ACTIVE;
    return d->generation;
}
static inline int dma_active(const DmaLease *d,uint32_t id){
    return d->state==DMA_ACTIVE&&d->generation==id;
}
// Success here detaches exactly one client. Hardware still owns the slot.
static inline int dma_detach(DmaLease *d,uint32_t id){
    if(!dma_active(d,id))return 0;
    d->state=DMA_DRAINING;
    return 1;
}
// Only call after matching hardware retirement or proven quiescence.
// Return true only when a live client is owed a result.
static inline int dma_retire(DmaLease *d,uint32_t id){
    if(d->generation!=id||d->state==DMA_FREE)return 0;
    int deliver=d->state==DMA_ACTIVE;
    d->state=DMA_FREE;
    return deliver;
}
#endif
