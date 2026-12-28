#include <stdio.h>
#include <assert.h>
#include "core/pages.h"
int main(void){
    assert(!pages_add(0,256)&&!pages_add(UINT64_MAX-4095,2));
    assert(pages_add(0,260)&&pages_add(0x100000000ULL,32));
    assert(!pages_add(0x101000,6)&&managed==36&&available==36);
    uint64_t high=pages_get(16,0),low=pages_get(1,1),tail=pages_get(3,1);
    assert(high==0x100000000ULL&&low==0x100000&&tail==0x101000);
    assert(!pages_get(1,1)&&!pages_get(0,0)&&!pages_put(tail+4096));
    assert(pages_put(low)&&!pages_put(low)&&!pages_get(2,1));
    assert(pages_put(tail)&&pages_get(4,1)==low);
    assert(pages_put(low)&&pages_put(high)&&available==managed);
    puts("PASS page pool low-memory exclusions, DMA32, reuse, exhaustion, double free");
}
