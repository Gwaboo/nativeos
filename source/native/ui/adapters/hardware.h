// Read controller-owned state on core 0. No MMIO, descriptor requests,
// PCI rescans or filesystem calls that perform I/O in the paint path.
_Static_assert((int)MAX_DEVICES<=HW_PCI_LIMIT,"Device Manager capacity");
static unsigned hw_pci_count(void){return device_count;}
static unsigned hw_cores(void){return speed_pages[2]?4:1;}
static unsigned hw_load(unsigned index){return loads[index];}
static PciInfo hw_pci(unsigned i){
    const Device *d=devices+i;
    XHost *hc=xhost_for(d);
    PciInfo p={.id=d->id,.address=d->key,.cls=d->class_rev>>8,.revision=d->class_rev&255,
               .msi=d->msi,.msix=d->msix};
    const char *graphics=gpu_name(d);
    if(graphics){
        p.driver=graphics;
        p.status=outputs.count?DEVICE_RUNNING:DEVICE_NO_LINK;
    }else if(d->key==nic_key&&bar){
        p.driver="RTL8168H";p.irq=msi_live?1:0;
        p.status=panel.mbps?DEVICE_LINK:DEVICE_NO_LINK;
    }else if(d->key==nv.pci&&d->id==nv.id){
        p.driver="Native NVMe";p.irq=nv_irq_mode;
        p.status=nv.stage==20?DEVICE_READY:DEVICE_FAILED;
    }else if(hc){
        p.driver="Native xHCI";p.irq=hc->mode;p.ports=hc->ports;
        p.status=hc->state==X_RUNNING?DEVICE_RUNNING:DEVICE_STOPPED;
    }else if(wifi.dev==d){
        p.driver="Intel 8265";p.irq=wifi.irq;
        p.status=wifi.regs?DEVICE_NO_LINK:DEVICE_FAILED;
    }else if(hd.dev==d){
        p.driver="Intel HD Audio";p.irq=hd.irq;
        p.status=hd.fault?DEVICE_FAILED:hd.started?DEVICE_READY:DEVICE_DETECTED;
    }
    return p;
}
static const char *usb_format(unsigned);
static unsigned hw_usb_count(void){
    unsigned n=0;
    for(unsigned i=0;i<xhost_count;i++)n+=xhosts[i].used;
    return n;
}
static UsbInfo hw_usb(unsigned i){
    const XSlot *s=NULL;
    for(unsigned j=0;j<xhost_count;j++){
        const XHost *hc=xhosts+j;
        if(i<hc->used){s=hc->slots_used[i];break;}
        i-=hc->used;
    }
    if(!s||!s->port||s->retiring)return (UsbInfo){0};
    UsbInfo u={.controller=s->host->dev-devices,.port=s->port,.route=s->route,.vid=s->vid,.pid=s->pid,.cls=s->cls,
        .protocol=s->protocol,.ready=s->ready,.ejected=s->ejected,.capacity=s->capacity,
        .ports=s->ports,.speed=s->speed,.diag=s->diag};
    if(s->mouse){u.interval_us=s->mouse->interval_us;u.report_rate=s->mouse->rate;}
    for(unsigned k=0;k<X_MOUNTS;k++)if(usb_disk[k]==s){
        u.mount=k+1;u.writable=usb_writable(k);u.format=usb_format(k);break;
    }
    return u;
}
