// RTL8168H on a discovered PCI function. DMA ownership and protocol
// processing stay on the boot CPU. The ISR records work even during rendering.
#ifndef LAB_EVENTS_H
#define LAB_EVENTS_H
#include "core/timers/deadlines.h"
static unsigned msi_cap,msi_live,irq_stage;
static UINT64 naps,nap_ticks,empty_waits;
static void ether_events(void){
    if(!clock_ready||pci_read(nic_key,0)!=RTL_ID||!(pci_read(nic_key,4)&(1u<<20)))return;
    irq_stage=1;
    UINT32 cap=pci_read(nic_key,0x34)&255;
    for(unsigned i=0;i<48&&cap;i++){
        if(cap<0x40||cap>0xfc||(cap&3))return;
        UINT32 reg=pci_read(nic_key,cap);
        if((reg&255)==0x11&&(reg>>31))return; // don't replace active MSI-X
        if((reg&255)==5)msi_cap=cap;
        cap=(reg>>8)&255;
    }
    if(cap||!msi_cap||msi_cap>0xe8)return;
    irq_stage=2;
    unsigned id=cpu_leaf(1,0).b>>24;
    unsigned at=msi_cap,control=pci_read(nic_key,at)>>16;
    if(id>=255||(control&1))return;
    unsigned data=at+(control&128?12:8);
    UINT32 address=0xfee00000u|(id<<12);
    R16(0x3c)=0;
    pci_write32(nic_key,at+4,address);
    if(control&128)pci_write32(nic_key,at+8,0);
    pci_write16(nic_key,data,VECTOR_ETHER);
    if(control&256)pci_write32(nic_key,data+4,pci_read(nic_key,data+4)&~1u);
    irq_stage=3;
    if(pci_read(nic_key,at+4)!=address||(pci_read(nic_key,data)&65535)!=VECTOR_ETHER)return;
    pci_write16(nic_key,at+2,(control&~0x70u)|1);
    msi_live=(pci_read(nic_key,at)>>16)&1;
    if(msi_live){
        // RX OK, RX error and link change stay enabled while core 0 works.
        // receive() and link_changed() acknowledge the device status.
        R16(0x3c)=0x23;
        if((R16(0x3c)&0x23)==0x23)irq_stage=4;
        else{R16(0x3c)=0;msi_live=0;}
    }
}
static UINT64 wifi_delay(UINT64 now,UINT64 delay);
static UINT64 audio_delay(UINT64 now,UINT64 delay);
static UINT64 usb_delay(UINT64 now,UINT64 delay);
// Before DMA starts, only the local timer and USB can wake us.
// Once started, link changes and RX use the same wake path as SSH.
static void idle_window(UINT64,UINT64,int);
static void network_wait(UINT64 until,int enabled){
    UINT64 start=ticks();
    Deadlines tasks={chart_time+hz/5,paint+hz,until,0};
    UINT64 delay=usb_delay(start,next_wait(start,tasks,hz/5));
    delay=audio_delay(start,delay);
    delay=wifi_delay(start,delay);
    idle_window(start,delay,enabled);
}
static void idle_window(UINT64 start,UINT64 delay,int enabled){
    if(!delay)return;
    if(enabled&&!(ring->r[rd].flags&OWN))return;
    if(!clock_ready){
        // No timer can wake HLT. Yield one instruction before servicing
        // devices again rather than spinning through the whole interval.
        __asm__ volatile("pause");
        wait_ticks+=ticks()-start;empty_waits++;return;
    }
    int irq=enabled&&msi_live;
    if(enabled&&!irq&&delay>hz/10000)delay=hz/10000;
    if(irq&&((R16(0x3e)&0x23)||!(ring->r[rd].flags&OWN)))return;
    if(clock_sleep(start,delay)){
        UINT64 elapsed=ticks()-start;
        nap_ticks+=elapsed;wait_ticks+=elapsed;naps++;
    }
}
void lab_wait(uint64_t tcp_us){
    if(!tcp_us)return;
    UINT64 deadline=lease_start+hz*(lease/2);
    if(tcp_us<=200000){
        UINT64 tcp=ticks()+tcp_us*hz/1000000;
        if(tcp<deadline)deadline=tcp;
    }
    // A pending SSH operation supplies a one-shot hint on each poll.
    // Consuming it here avoids a stale deadline after session cancellation.
    if(command_due&&command_due<deadline)deadline=command_due;
    command_due=0;
    network_wait(deadline,1);
}
void lab_irqs(uint64_t *v){
    v[0]=clock_ready?(tsc_mode?2:1):0;v[1]=hz;v[2]=clock_irqs;
    if(speed_ready)for(unsigned i=0;i<3;i++)v[3+i]=speed_pages[i][0x220/4];
    v[6]=ether_irqs;v[7]=other_irqs;v[8]=irq_stage;
    v[9]=naps;v[10]=nap_ticks/(hz/1000);v[11]=empty_waits;v[12]=usb_irqs;
    v[13]=clock_ready&&interrupts_enabled();v[14]=foreground_irqs;
}
#endif
