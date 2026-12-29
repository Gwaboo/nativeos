// One MSI-X table entry or a single MSI. Only the boot CPU submits I/O.
// Interrupts are wakeups. CQ phase, SQID, CID and status remain authoritative.
static unsigned nv_prepared;
static void nv_prepare_irq(void){
    Device *d=pci_device(nv.pci);
    if(!d||d->id!=nv.id||pci_base(d,0)!=nv.mmio)return;
    nv_prepared=device_vector(d,VECTOR_NV);
    if(nv_prepared!=2)reg_set(0x0c,~0u);
}
static void nvme_events(void){
    if(nv.stage!=13||!clock_ready||!nv_prepared)return;
    Device *d=pci_device(nv.pci);
    unmask_device_vector(d,nv_prepared);
    if(nv_prepared==1)reg_set(0x10,1);
    nv_irq_mode=nv_prepared;
}
