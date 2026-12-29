// RTL8168H on a discovered PCI function. DMA ownership and protocol
// processing stay on the boot CPU. The ISR records work even during rendering.
#ifndef LAB_EVENTS_H
#define LAB_EVENTS_H
static unsigned msi_cap,msi_live,irq_stage,tx_blocked;
enum { RTL_RX_LINK=0x23,RTL_TX=0x0c }; // RTL8168 IntrMask / IntrStatus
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
        // link_changed() acknowledges the device status before receive().
        R16(0x3c)=RTL_RX_LINK;
        if((R16(0x3c)&RTL_RX_LINK)==RTL_RX_LINK)irq_stage=4;
        else{R16(0x3c)=0;msi_live=0;}
    }
}
// smoltcp must be able to pair RX with a TX token. Enable TxOK / TxErr
// only when it cannot claim that token. Do not consume or recycle the RX.
static void tx_resume(void){
    if(msi_live){R16(0x3c)=RTL_RX_LINK;R16(0x3e)=RTL_TX;}
    tx_blocked=0;
}
static inline int tx_credit(void){
    if(ring->t[wr].flags&OWN){
        if(msi_live){
            R16(0x3e)=RTL_TX;
            if(!tx_blocked)R16(0x3c)=RTL_RX_LINK|RTL_TX;
            (void)R16(0x3c);
        }
        tx_blocked=1;
        // Completion could precede interrupt enable. Recheck after the flush.
        if(ring->t[wr].flags&OWN)return 0;
    }
    if(tx_blocked)tx_resume();
    return 1;
}
// A queued descriptor is runnable only when its reply slot is free.
// Bound missed TX interrupts by the same recovery interval as polling RX.
static UINT64 ether_delay(UINT64 delay){
    if(tx_blocked){
        if(!(ring->t[wr].flags&OWN))return 0;
        return delay>ticks_us(100)?ticks_us(100):delay;
    }
    if(!(ring->r[rd].flags&OWN))return 0;
    if(!msi_live)return delay>ticks_us(100)?ticks_us(100):delay;
    UINT16 status=R16(0x3e);
    // An inaccessible device reads back all ones, never a runnable packet.
    if(status==0xffff)return delay>ticks_ms(100)?ticks_ms(100):delay;
    return (status&RTL_RX_LINK)||!(ring->r[rd].flags&OWN)?0:delay;
}
#endif
