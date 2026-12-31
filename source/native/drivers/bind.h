// Driver selection is cold. The selected drivers own their IRQs, DMA and
// device state. No registry lookup is needed on a transfer completion.
static int driver_bind_usb(XSlot *s,const UsbConfig *config,unsigned cfg){
    UsbInterface f=config->function;
    s->cls=f.cls;s->in=f.in;s->out=f.out;s->protocol=f.protocol;
    switch(s->cls){
    case USB_HID:return xhid(s,config,cfg);
    case USB_AUDIO:return ua_bind(s,config->audio,cfg);
    case USB_STORAGE:return xstorage_bind(s,f,cfg);
    case USB_HUB:return xhub_bind(s,f,cfg);
    default:return 0;
    }
}

// Shared by the local PCI loader and Device Manager. Inspect live owners
// without touching the bus or re-running a probe during a paint.
enum { DRIVER_FREE,DRIVER_GPU,DRIVER_NET,DRIVER_DISK,DRIVER_USB,DRIVER_WIFI,DRIVER_HDA };
typedef struct {unsigned kind;const char *name;XHost *usb;} DriverBinding;
static DriverBinding driver_builtin(const Device *d){
    const char *gpu=gpu_name(d);
    if(gpu)return (DriverBinding){DRIVER_GPU,gpu,NULL};
    if(nic_key&&d->key==nic_key)return (DriverBinding){DRIVER_NET,virt.common?"VirtIO net":"RTL8168H",NULL};
    if(d->key==nv.pci&&d->id==nv.id){
#ifdef NATIVE_PORTABLE
        if(ahci.selected)return (DriverBinding){DRIVER_DISK,"Native AHCI",NULL};
#endif
        return (DriverBinding){DRIVER_DISK,"Native NVMe",NULL};
    }
    XHost *hc=xhost_for(d);
    if(hc)return (DriverBinding){DRIVER_USB,"Native xHCI",hc};
    if(radio_owns(d))return (DriverBinding){DRIVER_WIFI,radio->name,NULL};
    if((d->class_rev>>16)==0x0403)return (DriverBinding){.kind=DRIVER_HDA};
    return (DriverBinding){0};
}
static int module_reserved(const Device *d){
    return !d||driver_builtin(d).kind!=DRIVER_FREE;
}

static __attribute__((cold)) void usb_online(void){
    if(xhosts||usb_closing)return;
    unsigned n=0;
    for(unsigned i=0;i<device_count;i++)if((devices[i].class_rev>>8)==0x0c0330)n++;
    if(!n)return;
    xhosts=xpage(NULL,(n*sizeof(*xhosts)+4095)/4096);
    if(!xhosts)return;
    for(unsigned i=0;i<device_count;i++){
        Device *d=devices+i;
        if((d->class_rev>>8)!=0x0c0330)continue;
        XHost *hc=xhosts+xhost_count++;
        hc->dev=d;hc->state=1;
    }
    usb_starting=n;
    // io_submit prepends tasks. Queue in reverse PCI order for cold boot.
    while(n){
        XHost *hc=xhosts+--n;
        if(!io_park)xonline(hc);
        else if(!task_start(&hc->task,hc,xonline_run)){
            hc->state=0;usb_starting--;
        }
    }
}
