// Simulate two independent controllers without any real MMIO or clocks.
#include <assert.h>
#include <stdio.h>
#include "native.c"
static XTrb rings[2][256];
static UINT32 regs[2][8];
static void step(void *ctx){
    unsigned *called=ctx;
    (*called)++;
    engine_progress(NULL,0); // reentry cannot steal either completion
}
static void completions(void){
    // A shared engine pass may observe a finished DMA alongside a pending one.
    UINT32 entry[4]={0},mmio[8]={0},word=0;
    nv.mmio=(UINTN)mmio;
    NvCompletion cq={entry,1};
    RegisterCheck reg={&word,3,2,4,0};
    Engine e={100,50};
    assert(engine_poll(&e,nv_complete,&cq,128)==IO_PENDING&&e.delay==28);
    assert(engine_poll(&e,register_probe,&reg,120)==IO_PENDING&&e.delay==20);
    entry[3]=1<<16;
    assert(engine_poll(&e,nv_complete,&cq,128)==IO_DONE);
    word=6;assert(engine_poll(&e,register_probe,&reg,120)==IO_DONE);
    entry[3]=0;mmio[7]=2;word=~0u;
    assert(engine_poll(&e,nv_complete,&cq,128)==IO_FAILED);
    assert(engine_poll(&e,register_probe,&reg,120)==IO_FAILED);
    nv.mmio=0;
    puts("PASS shared NVMe completion, register match, fatal status and missing device");
}
static void dma_lifetime(void){
    DmaLease d={0};
    uint32_t tag=dma_begin(&d,5);
    assert(tag&&dma_active(&d,tag)&&!dma_begin(&d,6));
    assert(!dma_detach(&d,tag+1)&&dma_detach(&d,tag));
    assert(!dma_detach(&d,tag)&&!dma_begin(&d,7)&&d.state==DMA_DRAINING);
    assert(!dma_retire(&d,tag+1)&&d.state==DMA_DRAINING);
    assert(!dma_retire(&d,tag)&&d.state==DMA_FREE);
    uint32_t next=dma_begin(&d,8);
    assert(next!=tag&&!dma_retire(&d,tag)&&dma_active(&d,next));
    assert(dma_retire(&d,next)&&!dma_retire(&d,next));
    d.generation=UINT32_MAX;
    assert(dma_begin(&d,0)==1);
    puts("PASS DMA cancellation, late retirement, stale generation and exact-once release");
}
static void nv_lifetime(void){
    static StoragePages pages;
    static UINT32 mmio[0x1100/4];
    nv.mmio=(UINTN)mmio;nv.dma=&pages;nv.stride=4;
    nv.stage=20;nv.vol.disk.blocks=8;nv.cursor[1].phase=1;
    hz=1000000;
    UINT32 id=nv_begin(READ_SECTOR,1,1,NULL);
    assert(id&&nv.cursor[1].tail==1);
    UINT32 stale=id+1;
    Engine e={nv_io.lease.end-1,1000};
    assert(nv_step(&stale,&e)==IO_FAILED&&nv_step(&id,&e)==IO_PENDING&&e.delay==1);
    volatile UINT32 *cq=pages.q[1].cq[0];
    cq[2]=1<<16;cq[3]=(1<<16)|nv.cursor[1].cid;
    e.now++;
    assert(nv_step(&id,&e)==IO_DONE&&!nv_io.lease.state&&nv.cursor[1].head==1);
    assert(nv_step(&id,&e)==IO_FAILED);
    id=nv_begin(READ_SECTOR,2,1,NULL);
    assert(id);e.now=nv_io.lease.end;
    assert(nv_step(&id,&e)==IO_TIMEOUT&&nv_io.lease.state==DMA_DRAINING);
    cq=pages.q[1].cq[1];cq[2]=1<<16;cq[3]=(1<<16)|nv.cursor[1].cid;
    pages.data[0]=91;
    UINT8 src[512]={0};
    lab_enabled=1;
    assert(!lab_blocks(1,0,1,src)&&pages.data[0]==91);
    assert(nv_step(&id,&e)==IO_FAILED&&nv.cursor[1].head==1);
    assert(nv_io.lease.state==DMA_DRAINING&&nv.err==0x10000);
    puts("PASS NVMe boundary success, stale ticket and DMA page quarantined on timeout");
}
static void worker_wake(void){
    uint64_t until=0;
    hz=1000000;
    assert(await_worker(10,&until,1)==2&&until==100010&&command_wake.due==110);
    assert(wake_at_ticks(85));
    assert(await_worker(80,&until,1)==2&&command_wake.due==110);
    assert(wake_cancel());
    assert(await_worker(109,&until,1)==2&&command_wake.due==110);
    assert(await_worker(110,&until,1)==2&&command_wake.due==210);
    assert(await_worker(100000,&until,1)==2&&command_wake.due==until);
    assert(await_worker(until,&until,1)==-2&&!timers.head);
    worker_irqs=1;until=0;
    assert(await_worker(42,&until,1)==2&&command_wake.due==until);
    assert(await_worker(43,&until,0)==2&&command_wake.due==143);
    assert(await_worker(52,&until,1)==2&&command_wake.due==143);
    assert(timer_cancel(&command_wake));worker_irqs=0;
    puts("PASS early device wake preserves worker probe, verified IPI removes probes");
}
int main(void){
    completions();
    dma_lifetime();
    worker_wake();
    XHost hosts[2]={0};
    unsigned called=0;
    for(unsigned i=0;i<2;i++){
        hosts[i].state=X_RUNNING;
        hosts[i].cycle=1;
        hosts[i].events=rings[i];
        hosts[i].intr=(UINT8*)regs[i];
        rings[i][0][3]=(32u<<10)|1;
    }
    xhosts=hosts;xhost_count=2;bar=1;
    lab_transport(step,&called);
    engine_progress(hosts,0);
    assert(called==1&&!hosts[0].head&&hosts[1].head==1);
    rx_held=1;
    engine_progress(hosts+1,0);
    assert(called==1&&hosts[0].head==1&&hosts[1].head==1);
    rx_held=0;session_ended=1;
    engine_progress(NULL,0);assert(called==1);
    session_ended=0;lab_transport(NULL,NULL);
    engine_progress(NULL,0);assert(called==1);
    XCompletion request={hosts,0x1230,33,NULL,NULL};
    Engine e={17,200};
    assert(engine_poll(&e,xdrain,&request,20)==IO_PENDING&&e.delay==3);
    rings[0][1][0]=0x1230;rings[0][1][2]=1<<24;rings[0][1][3]=(33u<<10)|1;
    assert(engine_poll(&e,xdrain,&request,20)==IO_DONE&&hosts[0].head==2);
    nv_lifetime();
    puts("PASS I/O progress, owner exclusion, reentry, borrowed RX and cancelled sessions");
}
