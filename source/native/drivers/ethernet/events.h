// RTL8168H on a discovered PCI function. DMA ownership and protocol
// processing stay on the boot CPU. The ISR records work even during rendering.
#ifndef LAB_EVENTS_H
#define LAB_EVENTS_H
static unsigned msi_cap,msi_live,irq_stage,tx_blocked;
static UINT64 quiet_until,quiet_irq,phy_due;
enum { RTL_RX=0x03,RTL_RX_LINK=RTL_RX|0x20,RTL_TX=0x0c }; // RTL8168 IntrMask / IntrStatus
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
    if(msi_live){R16(0x3c)=RTL_RX_LINK;RTL_INTR_ACK(RTL_TX);}
    tx_blocked=0;
}
static inline int tx_credit(void){
    if(ring->t[wr].flags&OWN){
        quiet_until=0;
        if(msi_live){
            RTL_INTR_ACK(RTL_TX);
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
// IntrStatus carries the link edge. A PHY speed read on every packet
// would force a second PCIe round trip. Validate the level periodically
// even on a busy link, and at every check when MSI is unavailable.
static inline int ether_online(UINT64 now){
    if(msi_live&&phy_due&&tick_before(now,phy_due)){
        // The last ready descriptor proves RX work. Acknowledge RX only,
        // then flush that posted write with the required link status read.
        // Delay and the next receive both recheck DMA and the IRQ count.
        if(!tx_blocked&&!(ring->r[rd].flags&OWN)&&
           (ring->r[(rd+1)%NR].flags&OWN)&&!(ring->t[wr].flags&OWN)){
            UINT64 irq=ether_irqs;
            RTL_INTR_ACK(RTL_RX);
            UINT16 status=RTL_INTR_STATUS();
            if(!(status&~RTL_TX)&&irq==ether_irqs){
                quiet_irq=irq;
                quiet_until=tick_before(phy_due,lease_due)?phy_due:lease_due;
            }
            return !link_status(status);
        }
        return !link_changed();
    }
    if(link_changed()||!link_mbps())return 0;
    phy_due=now+ticks_ms(100);
    return 1;
}
// Reuse a confirmed empty ring on unrelated timer wakes only. Always
// check both DMA cursors, including the first turn that could block TX.
static inline int ether_quiet(UINT64 now){
    if(msi_live&&!tx_blocked&&tick_before(now,quiet_until)&&
       (ring->r[rd].flags&OWN)&&!(ring->t[wr].flags&OWN)&&ether_irqs==quiet_irq)return 1;
    quiet_until=0;
    return 0;
}
// A queued descriptor is runnable only when its reply slot is free.
// Bound missed TX interrupts by the same recovery interval as polling RX.
static UINT64 ether_delay(UINT64 start,UINT64 delay){
    if(tx_blocked){
        if(!(ring->t[wr].flags&OWN))return 0;
        return delay>ticks_us(100)?ticks_us(100):delay;
    }
    if(!(ring->r[rd].flags&OWN))return 0;
    if(!msi_live)return delay>ticks_us(100)?ticks_us(100):delay;
    if(quiet_until)return ether_irqs==quiet_irq?remaining(start,delay,quiet_until):0;
    // Take the counter before the final IntrStatus read. The device latch
    // covers an MSI arriving between the recheck and the active wait.
    UINT64 irq=ether_irqs;
    UINT16 status=RTL_INTR_STATUS();
    // An inaccessible device reads back all ones, never a runnable packet.
    if(status==0xffff)return delay>ticks_ms(100)?ticks_ms(100):delay;
    if((status&(RTL_RX_LINK|0x50))||!(ring->r[rd].flags&OWN)||irq!=ether_irqs)return 0;
    if(!lease_due||session_ended||(status&~RTL_TX))return delay;
    // Bound a lost link interrupt. Timer wakes must not slide this deadline.
    UINT64 cap=remaining(start,ticks_ms(100),lease_due);
    cap=remaining(start,cap,phy_due);
    if(!cap)return 0;
    quiet_irq=irq;
    quiet_until=start+cap;
    return delay<cap?delay:cap;
}
#endif
