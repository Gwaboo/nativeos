// Host-only. Exercise driver ownership independently of the app ABI.
#include <assert.h>
#include <stdio.h>
#include "hda_rules.h"
#include "core/dma.h"
typedef uint64_t UINT64;
typedef int (*IoStep)(void *,Engine *);
static struct { void *owner; } *pending_io;
#include "core/work.h"

typedef struct { DmaLease lease; uint32_t ticket; int completed; } Channel;
static int retire(void *ctx,Engine *e){
    Channel *ch=ctx;
    if(!ch->completed){engine_due(e,ch->lease.end);return IO_PENDING;}
    return dma_retire(&ch->lease,ch->ticket)?IO_DONE:IO_FAILED;
}
int main(void){
    NdPciId id={0xa2f08086,0x0403000f};
    assert(nd_matches(&hda_inventory,id) && !hda_inventory.control);
    NdPciDriver invalid=hda_inventory;
    invalid.revision++;assert(!nd_matches(&invalid,id));
    id.class_rev=0x0200000f;assert(!nd_matches(&hda_inventory,id));
    id=(NdPciId){0x12348086,0x04030000};assert(!nd_matches(&hda_inventory,id));

    IoWork wa,wb,duplicate;
    Channel a={0},b={0};
    assert(io_submit(&wa,retire,&a,&a));
    assert(!io_submit(&duplicate,retire,&a,&a));
    assert(io_submit(&wb,retire,&b,&b));
    a.ticket=dma_begin(&a.lease,100);
    b.ticket=dma_begin(&b.lease,200);
    assert(a.ticket&&b.ticket&&io_busy(&a)&&io_busy(&b));
    Engine engine={10,500};
    io_advance(&engine);
    assert(engine.delay==90 && wa.result==IO_PENDING && wb.result==IO_PENDING);
    assert(io_window(11,500)==89);
    assert(dma_detach(&a.lease,a.ticket));
    assert(!dma_begin(&a.lease,500));
    b.completed=1;
    io_advance(&engine);
    assert(wb.result==IO_DONE && !io_busy(&b) && io_busy(&a));
    assert(a.lease.state==DMA_DRAINING && wa.result==IO_PENDING);
    a.completed=1;
    io_advance(&engine);
    assert(wa.result==IO_FAILED && a.lease.state==DMA_FREE && !io_busy(&a));
    uint32_t fresh=dma_begin(&a.lease,600);
    assert(fresh && !dma_retire(&a.lease,a.ticket) && dma_active(&a.lease,fresh));
    assert(dma_retire(&a.lease,fresh) && !io_work && io_take(&wb)==IO_DONE);
    puts("PASS inventory rules, independent owners, conflict, DMA detach, late completion");
}
