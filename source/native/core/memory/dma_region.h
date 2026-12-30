#ifndef NATIVE_DMA_REGION_H
#define NATIVE_DMA_REGION_H
#include "../dma.h"
static inline int dma_region(const void *p,uint64_t bytes,int strict){
    return dma_span32(p,bytes)&&cache_dma(p,bytes,strict);
}
static inline int dma_admit32(uint32_t key,const void *p,uint64_t bytes,int strict){
    return dma_region(p,bytes,strict)&&dma_access(key,p,bytes);
}
#endif
