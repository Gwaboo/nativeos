// RTL8168H on a discovered PCI function. DMA ownership and protocol
// processing stay on the boot CPU. The ISR records work even during rendering.
#ifndef LAB_EVENTS_H
#define LAB_EVENTS_H
static unsigned msi_cap,msi_live,irq_stage;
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
// A queued descriptor or latched link event always wins over sleep.
static UINT64 ether_delay(UINT64 delay){
    if(!(ring->r[rd].flags&OWN))return 0;
    if(!msi_live)return delay>ticks_us(100)?ticks_us(100):delay;
    return (R16(0x3e)&0x23)||!(ring->r[rd].flags&OWN)?0:delay;
}
#endif
