// AP-owned, read-only NVMe queue. No BSP queue, filesystem or allocator
// calls from this path. The producer may only request workspace-relative LBAs.
#ifndef NATIVE_NV_READER_H
#define NATIVE_NV_READER_H
#include "pair.h"
#include "../../core/memory/lines.h"
#include "../../core/owner.h"
#include "../../core/dma.h"
typedef struct __attribute__((aligned(CACHE_LINE))) {
    NvWorkerSetup hw;
    uint64_t first,sectors,rate;
    uint32_t relative,count;
    uint32_t fault; // 0 healthy, 1 retired, 2 fenced, 3 unsafe to recheck
    uint64_t reads;
    uint16_t head,tail,cid,phase;
    unsigned pending,error;
    EngineChannel lease;
    QueueOwner owner;
} NvReader;
_Static_assert(sizeof(NvReader)%CACHE_LINE==0,"independent reader cache lines");
static inline uint8_t *reader_data(const NvReader *r){
    return (uint8_t *)(uintptr_t)(r->hw.dma+8192);
}
static int reader_submit(NvReader *r,Engine *turn){
    unsigned left=r->count;
    if(!left||left>NV_PAIR_READS*8||r->relative>=r->sectors||
       left>r->sectors-r->relative||!r->hw.qid||!r->rate||r->fault)return IO_FAILED;
    if(!channel_begin(&r->lease,channel_deadline(turn->now,2*r->rate)))return IO_FAILED;
    uint64_t block=r->first+r->relative;
    uint32_t (*ring)[16]=(void *)(uintptr_t)r->hw.dma;
    r->error=0;
    for(unsigned i=0;left;i++){
        unsigned n=left>8?8:left;
        uint32_t *sq=ring[r->tail];
        uint64_t data=r->hw.dma+8192+4096*i;
        for(unsigned j=0;j<16;j++)sq[j]=0;
        sq[0]=2|((uint32_t)++r->cid<<16);
        sq[1]=r->hw.ns;sq[6]=(uint32_t)data;sq[7]=data>>32;
        sq[10]=(uint32_t)block;sq[11]=block>>32;sq[12]=n-1;
        r->tail=(r->tail+1)%NV_PAIR_DEPTH;
        r->pending=(r->pending<<1)|1;
        left-=n;block+=n;
    }
    dma_publish32(r->hw.submit,r->tail);
    turn->delay=r->rate/100;
    return IO_PENDING;
}
static int reader_fail(NvReader *r,int status){
    // A timeout cannot prove that a device has stopped accessing memory.
    channel_cancel(&r->lease,channel_ticket(&r->lease));
    return status;
}
static int reader_step(void *ctx,unsigned events,Engine *turn){
    NvReader *r=ctx;
    if(events&OWNER_SUBMIT)return reader_submit(r,turn);
    volatile uint32_t (*cq)[4]=(void *)(uintptr_t)(r->hw.dma+4096);
    unsigned head=r->head;
    // At most four valid CQEs. Read the phase before consuming the body.
    while(r->pending){
        uint32_t info=cq[r->head][3];
        if(((info>>16)&1)!=r->phase)break;
        dma_acquire();
        uint32_t queue=cq[r->head][2];
        unsigned back=(uint16_t)(r->cid-(uint16_t)info);
        if((queue>>16)!=r->hw.qid||(uint16_t)queue>=NV_PAIR_DEPTH||
           back>=NV_PAIR_READS||!(r->pending&(1u<<back)))
            return reader_fail(r,IO_FAILED);
        if(info>>17)r->error=1;
        r->pending&=~(1u<<back);
        if(++r->head==NV_PAIR_DEPTH){r->head=0;r->phase^=1;}
    }
    if(head!=r->head)*r->hw.complete=r->head;
    if(!r->pending){
        // No other commands can own this CQ. Reject a surplus CQE before
        // a future request can claim its CID or expose stale data.
        if(((cq[r->head][3]>>16)&1)==r->phase)return reader_fail(r,IO_FAILED);
        channel_retire(&r->lease,channel_ticket(&r->lease));
        return r->error?IO_FAILED:IO_DONE;
    }
    if(channel_expired(&r->lease,turn->now))return reader_fail(r,IO_TIMEOUT);
    channel_due(&r->lease,turn);
    if(turn->delay>r->rate/100)turn->delay=r->rate/100;
    return IO_PENDING;
}
static void reader_finish(void *ctx,int status){
    NvReader *r=ctx;
    if(status==IO_DONE){
        uint64_t n=__atomic_load_n(&r->reads,__ATOMIC_RELAXED);
        __atomic_store_n(&r->reads,n+1,__ATOMIC_RELAXED);
    }else owner_publish(&r->fault,channel_draining(&r->lease)?2:1);
}
// A valid late IRQ can prove retirement for shutdown. Never revive the
// original caller, clear an invalid tag or reuse a failed queue.
static void reader_late(void *ctx,uint64_t now){
    NvReader *r=ctx;
    if(r->owner.result!=IO_TIMEOUT||r->fault!=2||!channel_draining(&r->lease))return;
    if(!r->hw.status||*r->hw.status!=1)goto unsafe;
    Engine turn={now,INT64_MAX};
    int rc=reader_step(r,OWNER_INTERRUPT,&turn);
    if(*r->hw.status!=1||(rc==IO_FAILED&&channel_pending(&r->lease)))goto unsafe;
    if(channel_pending(&r->lease))return;
    channel_quiesce(&r->lease);
    owner_publish(&r->fault,1);
    return;
unsafe:
    // A later return to RDY cannot establish the identity of the queue.
    owner_publish(&r->fault,3);
}
static void reader_bind(NvReader *r,const NvWorkerSetup *hw,uint64_t first,
                        uint64_t sectors,uint64_t rate){
    r->hw=*hw;r->first=first;r->sectors=sectors;r->rate=rate;r->phase=1;
    r->owner=(QueueOwner){.step=reader_step,.finish=reader_finish,.late_irq=reader_late,.context=r};
}
#endif
