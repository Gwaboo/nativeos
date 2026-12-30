// Use the production page allocator and firmware-format walker. Only the
// remapping registers are synthetic. A flush completion can be withheld.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "core/memory/pages.h"
enum { MAX_DEVICES=8, MT_WB=1, mapping_types=0 };
static _Alignas(4096) uint8_t ram[8<<20];
static _Alignas(4096) uint64_t entries[512],root[512];
static const volatile uint64_t *iommu_page(uint64_t a){return (void *)(uintptr_t)a;}
#include "core/memory/iommu.h"
static unsigned span_type(int unused,uint64_t p,uint64_t n){
    (void)unused;
    return p>=(uintptr_t)ram&&p+n<=(uintptr_t)ram+sizeof ram?MT_WB:0;
}
#define zero(p,n) memset(p,0,n)
static uint8_t (*ring)[4096];
static struct {uint8_t (*dma)[4096];} nv;
#include "core/memory/domain.h"
static unsigned fail,invalidations;
static int domain_sync(DmaDomain *d,int context){
    (void)d;(void)context;invalidations++;return !fail;
}
static int domain_attach(DmaDomain *d){
    d->root=dma_table(1);
    if(!d->root)return 0;
    d->slot=entries+d->rid*(domains->amd?4:2);
    d->slot[0]=(uintptr_t)d->root|(domains->amd?AMD_RW|(4<<9)|3:1);
    d->slot[1]=domains->amd?d->rid:2|(d->rid<<8);
    return 1;
}
static DmaMap map;
static void check(unsigned amd){
    memset(entries,0,sizeof entries);memset(live,0,sizeof live);
    used_ranges=managed=available=0;fail=0;
    assert(pages_add((uintptr_t)ram,sizeof ram/4096));
    map=(DmaMap){.amd=amd,.levels=4};domains=&map;
    root[0]=(uintptr_t)entries|1;
    DmaUnit unit={.amd=amd,.root=(uintptr_t)(amd?entries:root),.cap=1024};
    dma_units=&unit;dma_count=1;
    dma_guard.failed=dma_guard.mapped=0;
    dma_guard.allows=domain_admit;dma_guard.retire=domain_retire;
    uint64_t before=available,a=pages_get(515,1),b=pages_get(1,1),c=pages_get(3,1);
    assert(a&&b&&c);
    assert(!domain_admit(1,a,a+1)&&!domain_admit(1,a,b+4096));
    assert(domain_admit(1,a,b)&&domain_admit(1,b,b+4096));
    assert(!domain_admit(2,a,b)&&domain_admit(2,c+4096,c+8192));
    assert(dma_guard.mapped==517);
    unsigned done=invalidations;
    assert(domain_admit(1,a,b)&&invalidations==done);
    assert(dma_inherited(1,a,b+4096)&&!dma_inherited(1,a,b+4097));
    assert(!dma_inherited(2,a,b)&&!dma_inherited(1,c+4096,c+8192));
    assert(dma_inherited(2,c+4096,c+8192)&&!dma_inherited(2,c,c+4096));
    assert(pages_put(a)&&!dma_inherited(1,a,b)&&dma_inherited(1,b,b+4096));
    assert(pages_put(b)&&pages_put(c)&&available==before);
    assert(!dma_guard.mapped&&!dma_inherited(2,c+4096,c+8192));
    // Exhaust table space midway through a new mapping. No leaf is live.
    a=pages_get(1,1);
    uint64_t hold=pages_get(available-2,1);
    assert(hold&&available==2&&!domain_admit(2,a,a+4096)&&available==2);
    assert(pages_put(hold)&&domain_admit(2,a,a+4096));
    fail=1;before=available;
    assert(!pages_put(a)&&dma_guard.failed&&available==before);
    assert(pages_get(1,1)!=a&&!domain_admit(1,a,a+4096));
}
int main(void){
    check(0);check(1);
    puts("PASS VT-d and AMD-Vi private domains, cross-table spans, scratch, revocation, reuse and timeout quarantine");
}
