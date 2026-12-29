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
int main(void){
    completions();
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
    puts("PASS I/O progress, owner exclusion, reentry, borrowed RX and cancelled sessions");
}
