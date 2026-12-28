// Read controller-owned state on core 0. No MMIO, descriptor requests,
// PCI rescans or filesystem calls that perform I/O in the paint path.
_Static_assert((int)MAX_DEVICES<=HW_PCI_LIMIT&&(int)X_SLOTS<=HW_USB_LIMIT,"Device Manager capacity");
static unsigned hw_pci_count(void){return device_count;}
static unsigned hw_cores(void){return speed_pages[2]?4:1;}
static unsigned hw_load(unsigned index){return loads[index];}
static PciInfo hw_pci(unsigned i){
    const Device *d=devices+i;
    PciInfo p={.id=d->id,.address=d->key,.cls=d->class_rev>>8,.revision=d->class_rev&255,
               .msi=d->msi,.msix=d->msix};
    if(d->key==nic_key&&bar){
        p.driver="RTL8168H";p.irq=msi_live?1:0;
        p.status=panel.mbps?DEVICE_LINK:DEVICE_NO_LINK;
    }else if(d->key==nv.pci&&d->id==nv.id){
        p.driver="Native NVMe";p.irq=nv_irq_mode;
        p.status=nv.stage==20?DEVICE_READY:DEVICE_FAILED;
    }else if(wifi.dev==d){
        p.driver="Intel 8265";p.irq=wifi.irq;
        p.status=wifi.regs?DEVICE_NO_LINK:DEVICE_FAILED;
    }else if(hd.dev==d){
        p.driver="Intel HD Audio";p.irq=hd.irq;
        p.status=hd.fault?DEVICE_FAILED:hd.started?DEVICE_READY:DEVICE_DETECTED;
    }else if(xc.dev==d){
        p.driver="Native xHCI";p.irq=xc.mode;p.ports=xc.ports;
        p.status=xc.state==10?DEVICE_RUNNING:DEVICE_STOPPED;
    }
    return p;
}
static const char *usb_format(unsigned);
static UsbInfo hw_usb(unsigned i){
    if(i>=xc.used)return (UsbInfo){0};
    const XSlot *s=xc.slots_used+i;
    if(!s->port||s->retiring)return (UsbInfo){0};
    UsbInfo u={.port=s->port,.down=s->down,.vid=s->vid,.pid=s->pid,.cls=s->cls,
        .protocol=s->protocol,.ready=s->ready,.ejected=s->ejected,.capacity=s->capacity,
        .ports=s->ports,.speed=s->speed,.diag=s->diag};
    if(s->mouse){u.interval_us=s->mouse->interval_us;u.report_rate=s->mouse->rate;}
    for(unsigned k=0;k<X_SLOTS;k++)if(usb_disk[k]==s){
        u.mount=k+1;u.writable=usb_writable(k);u.format=usb_format(k);break;
    }
    return u;
}
