// One MSI-X table entry or a single MSI. Only the boot CPU submits I/O.
// Interrupts are wakeups. CQ phase, SQID, CID and status remain authoritative.
static unsigned nv_irq_mode,nv_timeouts;
static UINT64 nv_sleeps;
static int nv_irq_wait(void){
    if(!nv_irq_mode)return 0;
    UINT64 before=clock_irqs,seen=nv_irqs;
    clock_arm(hz/100);
    clock_wait(1);
    clock_arm(0);
    nv_sleeps++;
    if(before!=clock_irqs&&seen==nv_irqs&&++nv_timeouts>=3)nv_irq_mode=0;
    return 1;
}
static unsigned nv_prepared;
static int device_vector(Device *d,UINT16 vector){
    unsigned id=cpu_leaf(1,0).b>>24;
    if(!d||id>=255||(pci_read(d->key,4)&6)!=6)return 0;
    UINT32 key=d->key,address=0xfee00000u|(id<<12);
    unsigned x=d->msix,m=d->msi;
    if((x&&(pci_read(key,x)>>31))||(m&&(pci_read(key,m)&0x10000)))return 0;
    if(x&&x<=0xf4){
        UINT32 c=pci_read(key,x)>>16,t=pci_read(key,x+4),bir=t&7,off=t&~7u;
        UINT64 base=pci_base(d,bir);
        if(base>=0x100000&&base<0x7fff00000000ULL&&d->length[bir]>=(UINT64)off+16){
            volatile UINT32 *entry=(void *)(UINTN)(base+off);
            pci_write16(key,x+2,c|0xc000);
            if((pci_read(key,x)>>30)!=3){pci_write16(key,x+2,c);return 0;}
            entry[3]=1;(void)entry[3];
            entry[0]=address;entry[1]=0;entry[2]=vector;
            if(entry[0]!=address||entry[1]||entry[2]!=vector){pci_write16(key,x+2,c);return 0;}
            // Keep the entry masked until the IDT and timer are ready.
            pci_write16(key,x+2,(c|0x8000)&~0x4000);
            return (pci_read(key,x)>>30)==2?2:0;
        }
    }
    if(!m||m>0xe8)return 0;
    unsigned c=pci_read(key,m)>>16,data=m+((c&128)?12:8);
    pci_write32(key,m+4,address);
    if(c&128)pci_write32(key,m+8,0);
    pci_write16(key,data,vector);

    if(pci_read(key,m+4)!=address||(pci_read(key,data)&65535)!=vector)return 0;
    pci_write16(key,m+2,(c&~0x70u)|1);
    return (pci_read(key,m)>>16)&1;
}
static void nv_prepare_irq(void){
    Device *d=pci_device(nv.pci);
    if(!d||d->id!=nv.id||pci_base(d,0)!=nv.mmio)return;
    nv_prepared=device_vector(d,VECTOR_NV);
    if(nv_prepared!=2)reg_set(0x0c,~0u);
}
static void nvme_events(void){
    if(nv.stage!=20||!clock_ready||!nv_prepared)return;
    Device *d=pci_device(nv.pci);
    if(nv_prepared==2){
        UINT32 t=pci_read(d->key,d->msix+4);
        volatile UINT32 *entry=(void *)(UINTN)(pci_base(d,t&7)+(t&~7u));
        entry[3]=0;(void)entry[3];
    }else{
        unsigned c=pci_read(d->key,d->msi)>>16;
        unsigned mask=d->msi+((c&128)?16:12);
        if(c&256)pci_write32(d->key,mask,pci_read(d->key,mask)&~1u);
        reg_set(0x10,1);
    }
    nv_irq_mode=nv_prepared;
}
