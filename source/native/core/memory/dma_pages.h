// The boot CPU allocates the persistent pages. An AP receives only its
// validated region. Install or check mappings at admission, never on the IRQ path.
#ifndef NATIVE_DMA_PAGES_H
#define NATIVE_DMA_PAGES_H
#include "../dma.h"
static inline int dma_region(const void *p,uint64_t bytes){
    return dma_span32(p,bytes)&&cache_dma(p,bytes);
}
static void *dma_pages(uint32_t key,unsigned count){
    uint64_t base=pages_get(count,1);
    if(!base)return NULL;
    void *p=(void *)(uintptr_t)base;
    uint64_t bytes=(uint64_t)count<<12;
    if(dma_region(p,bytes)&&dma_access(key,p,bytes))return p;
    // Never published to a device. No drain or quiesce needed.
    pages_put(base);
    return NULL;
}
#endif
