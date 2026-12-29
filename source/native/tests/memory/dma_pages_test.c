#include <assert.h>
#include <stdint.h>
#include <stdio.h>
static uint64_t next,freed;
static int writable;
static uint64_t pages_get(unsigned n,int low){assert(n&&low);return next;}
static void pages_put(uint64_t base){assert(!freed);freed=base;}
static int cache_dma(const void *p,uint64_t bytes){
    assert((uintptr_t)p==next&&bytes);
    return writable;
}
#include "core/memory/dma_pages.h"
int main(void){
    writable=1;
    assert(!dma_pages(1)&&!freed);
    next=0xfffff000;
    assert((uintptr_t)dma_pages(1)==next&&!freed);
    assert(!dma_pages(2)&&freed==next);
    freed=0;next=UINT64_C(1)<<32;
    assert(!dma_pages(1)&&freed==next);
    freed=0;next=0x201001;
    assert(!dma_pages(1)&&freed==next);
    freed=0;next=0x201000;writable=0;
    assert(!dma_pages(16)&&freed==next);
    assert(!dma_span32((void *)(uintptr_t)next,0));
    assert(!dma_span32((void *)(uintptr_t)next,UINT64_MAX));
    puts("PASS DMA32 boundaries, alignment, rejected cache type and unpublished page release");
}
