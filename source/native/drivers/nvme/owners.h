// Storage ownership stays explicit. Core 0 orders filesystem requests and
// writes. A selected reader owns its complete hardware path until retirement.
#ifndef NATIVE_NV_OWNERS_H
#define NATIVE_NV_OWNERS_H
#include "reader.h"
static NvReader nv_readers[NV_PAIR_WORKERS];
// Index 0 covers all other foreground work. Neither task can silently
// migrate to a different queue if its assigned owner is busy or down.
static unsigned nv_read_core[3];
static unsigned nv_selected_reader(void){
    return nv_read_core[executing==&desktop_job?1:executing==&remote_job?2:0];
}
_Static_assert(NV_PAIR_DEPTH==16&&NV_PAIR_READS*8==NV_READ_SECTORS,"NVMe group size");
static void nv_bind_workers(void){
    if(!nv_setup_workers())return;
    for(unsigned i=0;i<NV_PAIR_WORKERS;i++){
        if(!nv_worker_setup[i].qid)continue;
        NvReader *r=nv_readers+i;
#ifdef NATIVE_PORTABLE
        reader_bind(r,nv_worker_setup+i,binding.first,binding.count,hz);
#else
        reader_bind(r,nv_worker_setup+i,LAB_FIRST,LAB_COUNT,hz);
#endif
        __atomic_store_n((QueueOwner **)(speed_pages[i]+AP_QUEUE_PTR/4),&r->owner,__ATOMIC_RELEASE);
    }
}
static int reader_busy(unsigned i){
    const volatile UINT32 *p=speed_pages[i];
    return owner_word(p+AP_QUEUE_REQ/4)!=owner_word(p+AP_QUEUE_DONE/4);
}
static int nv_workers_idle(void){
    for(unsigned i=0;i<NV_PAIR_WORKERS;i++){
        NvReader *r=nv_readers+i;
        if(r->hw.qid&&(reader_busy(i)||owner_word(&r->fault)>1))return 0;
    }
    return 1;
}
// op=0 reports status. Groups of four select all, desktop or remote.
// Never switch queues under a client. The selected core is session-local.
static int lab_dma(unsigned op,uint64_t *v){
    for(unsigned j=0;j<16;j++)v[j]=0;
    v[0]=nv_read_core[0];v[16]=nv_read_core[1];v[17]=nv_read_core[2];
    if(nv.stage==20&&lab_enabled){
        v[1]=1;v[4]=1;v[8]=nv_irqs;v[12]=nv_bsp_reads;
        if(nv.err)v[2]=1;
        if((nv.reserved&NV_BSP_READERS)||nv_io.lease.state||nv_peer.lease.state)v[3]=1;
    }
    for(unsigned i=0;i<NV_PAIR_WORKERS;i++){
        NvReader *r=nv_readers+i;
        if(!r->hw.qid)continue;
        unsigned k=i+1,bit=1u<<k;
        v[1]|=bit;
        if(reader_busy(i)||(nv.reserved!=NV_EXCLUSIVE&&(nv.reserved&(bit<<1))))v[3]|=bit;
        if(nv.err||owner_word(&r->fault))v[2]|=bit;
        v[4+k]=r->hw.qid;
        v[8+k]=owner_word(speed_pages[i]+AP_QUEUE_IRQ/4);
        v[12+k]=__atomic_load_n(&r->reads,__ATOMIC_RELAXED);
    }
    if(!op)return 1;
    unsigned k=(op-1)%4,client=(op-1)/4;
    if(client>2||!(v[1]&(1u<<k)))return 0;
    if(v[2]&(1u<<k))return -2;
    if(power_pending||!nv_queue_idle()||!nv_workers_idle())return -1;
    if(client)nv_read_core[client]=k;
    else nv_read_core[0]=nv_read_core[1]=nv_read_core[2]=k;
    v[0]=nv_read_core[0];v[16]=nv_read_core[1];v[17]=nv_read_core[2];
    return 1;
}
typedef struct {
    const volatile uint32_t *done;
    NvReader *reader;
    uint64_t end;
    uint32_t ticket;
} ReaderReply;
static int reader_post(unsigned i,uint32_t rel,unsigned n,ReaderReply *reply){
    if(i>=NV_PAIR_WORKERS||!lab_enabled||nv.err||nv.stage!=20||
       !n||n>NV_READ_SECTORS||!lab_range(rel,n))return 0;
    NvReader *r=nv_readers+i;
    if(!r->hw.qid||reader_busy(i)||owner_word(&r->fault))return 0;
    volatile UINT32 *p=speed_pages[i];
    uint32_t id=owner_word(p+AP_QUEUE_REQ/4)+1;
    r->relative=rel;r->count=n;
    *reply=(ReaderReply){p+AP_QUEUE_DONE/4,r,ticks()+3*hz,id};
    return worker_post(p,AP_QUEUE_REQ,id);
}
static int reader_join(void *context,Engine *turn){
    ReaderReply *reply=context;
    if(owner_word(reply->done)==reply->ticket)return reply->reader->result;
    if(!tick_before(turn->now,reply->end))return IO_TIMEOUT;
    // Reply IPIs normally resume this waiter. Cover a busy ICR without
    // reading MMIO or an AP's CQ, even during missed-interrupt recovery.
    turn->delay=remaining(turn->now,ticks_ms(10),reply->end);
    return IO_PENDING;
}
static int nv_worker_read(unsigned core,uint32_t rel,unsigned count,uint8_t *dst){
    if(!core||!lab_range(rel,count))return 0;
    while(count){
        unsigned n=count>NV_READ_SECTORS?NV_READ_SECTORS:count;
        ReaderReply reply;
        if(!reader_post(core-1,rel,n,&reply))return 0;
        int rc=io_await(reader_join,&reply,&reply,ticks_ms(10));
        if(rc!=IO_DONE){
            // No client pointer was ever exported. A late DMA cannot touch
            // the retired caller. Fence writes if retirement is uncertain.
            if(owner_word(reply.done)!=reply.ticket||owner_word(&reply.reader->fault)>1)
                nv.err=0x10002;
            return 0;
        }
        cp(dst,reader_data(reply.reader),n*512);
        count-=n;rel+=n;dst+=n*512;
        if(count&&io_checkpoint)io_checkpoint(&nv);
    }
    return 1;
}
#endif
