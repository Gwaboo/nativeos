// Driver selection is cold. The selected drivers own their IRQs, DMA and
// device state. No registry lookup is needed on a transfer completion.
static int driver_bind_usb(XSlot *s,const UsbConfig *config,unsigned cfg){
    UsbInterface f=config->function;
    s->cls=f.cls;s->in=f.in;s->out=f.out;s->protocol=f.protocol;
    switch(s->cls){
    case USB_HID:return xhid(s,config,cfg);
#ifndef NATIVE_NO_USB_AUDIO
    case USB_AUDIO:return ua_bind(s,config->audio,cfg);
#endif
    case USB_STORAGE:return xstorage_bind(s,f,cfg);
    case USB_HUB:return xhub_bind(s,f,cfg);
    default:return 0;
    }
}

static __attribute__((cold)) void usb_online(Device *devices,unsigned device_count,unsigned first){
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
        hc->dev=d;hc->controller=first+i;hc->state=1;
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
