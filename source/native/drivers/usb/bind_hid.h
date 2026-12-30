// Configure interrupt IN endpoints independently. Only boot interfaces
// accept SET_PROTOCOL. Generic pointers must provide a usable input plan.
static int xhid(XSlot *s,const UsbConfig *cfg,unsigned value){
    if(!xctrl(s,0x900,value,0,0)||s->retiring)return 0;
    UsbInterface key=cfg->keyboard,mouse={0};
    MouseInput *m=(void *)(s->data+MOUSE_STATE);
    zero((UINT8*)m,sizeof(*m));
    if(key.in&&!xctrl(s,0xb21,0,key.number,0))return 0;
    // Prefer a declared mouse over an auxiliary HID interface.
    for(unsigned pass=0;pass<2&&!mouse.in;pass++)for(unsigned j=0;j<cfg->count;j++){
        UsbInterface f=cfg->pointer[j];
        if((f.protocol==0)!=pass||f.in==key.in||(key.in&&key.number==f.number))continue;
        int parsed=0;
        if(s->retiring)return 0;
        if(f.descriptor&&f.descriptor<=HID_MAX_DESCRIPTOR){
            zero(s->data,f.descriptor);
            if(!xctrl(s,0x681,0x2200,f.number,f.descriptor)||s->retiring)return 0;
            parsed=hid_parse(&m->layout,s->data,f.descriptor,f.bytes);
        }
        if(!parsed){
            m->layout=(HidLayout){0};
            if(!f.protocol)continue;
        }
        if(f.protocol&&!xctrl(s,0xb21,parsed,f.number,0))return 0;
        mouse=f;break;
    }
    if(s->retiring||(!mouse.in&&!key.in)||!xring(s->host,&s->rx))return 0;
    XRing *kr=mouse.in?&s->tx:&s->rx;
    if(mouse.in&&key.in&&!xring(s->host,kr))return 0;
    xcontext(s,0,0);
    if(mouse.in)xendpoint(s,&s->rx,mouse.in,X_INTERRUPT_IN,mouse.bytes,mouse.interval);
    if(key.in)xendpoint(s,kr,key.in,X_INTERRUPT_IN,key.bytes,key.interval);
    if(!xcommit_endpoints(s)||s->retiring)return 0;
    s->protocol=(key.in?1:0)|(mouse.in?2:0);
    if(mouse.in){s->mouse=m;mouse_start(s,mouse);}
    if(key.in){
        s->in=key.in;s->packet=8;s->iface=key.number;s->led_sent=~0u;
        xinput_post(s);xled(s);
    }
    return 1;
}
