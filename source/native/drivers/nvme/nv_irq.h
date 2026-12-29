// One MSI-X table entry or a single MSI. Only the boot CPU submits I/O.
// Interrupts are wakeups. CQ phase, SQID, CID and status remain authoritative.
static unsigned nv_irq_mode,nv_timeouts;
static UINT64 nv_sleeps;
static int nv_irq_wait(void){
    if(!nv_irq_mode)return 0;
    UINT64 before=clock_irqs,seen=nv_irqs;
    UINT64 end=ticks()+hz/100;
    io_yield(NULL,end);
    if(before!=clock_irqs||seen!=nv_irqs)nv_sleeps++;
    // Unrelated early wakeups do not count against the controller.
    if(seen!=nv_irqs)nv_timeouts=0;
    else if(ticks()>=end&&++nv_timeouts>=3)nv_irq_mode=0;
    return 1;
}
static unsigned nv_prepared;
static void nv_prepare_irq(void){
    Device *d=pci_device(nv.pci);
    if(!d||d->id!=nv.id||pci_base(d,0)!=nv.mmio)return;
    nv_prepared=device_vector(d,VECTOR_NV);
    if(nv_prepared!=2)reg_set(0x0c,~0u);
}
static void nvme_events(void){
    if(nv.stage!=20||!clock_ready||!nv_prepared)return;
    Device *d=pci_device(nv.pci);
    unmask_device_vector(d,nv_prepared);
    if(nv_prepared==1)reg_set(0x10,1);
    nv_irq_mode=nv_prepared;
}
