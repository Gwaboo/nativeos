// Simulate two independent controllers without any real MMIO or clocks.
#include <assert.h>
#include <stdio.h>
#include "native.c"
static XTrb rings[2][256];
static UINT32 regs[2][8];
static void step(void *ctx){
    unsigned *called=ctx;
    (*called)++;
    service_io(NULL,0); // reentry cannot steal either completion
}
int main(void){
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
    service_io(hosts,0);
    assert(called==1&&!hosts[0].head&&hosts[1].head==1);
    rx_held=1;
    service_io(hosts+1,0);
    assert(called==1&&hosts[0].head==1&&hosts[1].head==1);
    rx_held=0;session_ended=1;
    service_io(NULL,0);assert(called==1);
    session_ended=0;lab_transport(NULL,NULL);
    service_io(NULL,0);assert(called==1);
    puts("PASS I/O progress, owner exclusion, reentry, borrowed RX and cancelled sessions");
}
