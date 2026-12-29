// Hub-only state lives in the slot's existing page, between the control
// response and the change bitmap. No extra allocation on HID or disk slots.
typedef struct {UINT64 due;unsigned phase,tries;} HubPort;
static HubPort *hub_ports(XSlot *s){return (void *)(s->data+1024);}
_Static_assert((USB_HUB_PORTS+1)*sizeof(HubPort)<=2048,"hub page layout");
static int xhub_bind(XSlot *s,UsbInterface f,unsigned cfg){
    if(!xring(&s->rx)||!xctrl(s,0x900,cfg,0,0))return 0;
    s->packet=f.bytes<2?f.bytes:2;
    unsigned ss=s->speed>=4;
    if(ss&&!xctrl(s,0xc20,usb_depth(s->route),0,0))return 0;
    UINT8 *a=s->data;
    if(!xctrl(s,0x6a0,ss?0x2a00:0x2900,0,ss?12:7)||
       a[1]!=(ss?0x2a:0x29)||!a[2]||a[2]>USB_HUB_PORTS||s->packet*8<=a[2])return 0;
    s->ports=a[2];
    unsigned delay=a[5]*2+20;
    UINT32 *slot=xcontext(s,0,0);
    slot[0]|=1<<26;slot[1]|=s->ports<<24;
    if(s->speed==3)slot[2]|=((a[3]>>5)&3)<<16;
    xendpoint(s,&s->rx,f.in,X_INTERRUPT_IN,f.bytes,f.interval);
    if(!xcommit_endpoints(s))return 0;
    for(unsigned j=1;j<=s->ports;j++)if(!xctrl(s,0x323,8,j,0))return 0;
    HubPort *ports=hub_ports(s);
    zero((UINT8*)ports,(s->ports+1)*sizeof(*ports));
    ports[0].due=ticks()+ticks_ms(delay);s->host->due=1;
    return 1;
}
// External hub ports use USB class requests and a change bitmap. There is
// one interrupt IN transfer per hub. Consume it before borrowing the same
// DMA page for GET_STATUS, or use a separate address while it is posted.
static int hub_status(XSlot *h,unsigned port,UINT32 *status){
    if(h->retiring||!xctrl(h,0xa3,0,port,4))return 0;
    UINT32 st=u32le(h->data);*status=st;
    // USB 2 changes 0..4 use features 16..20. USB 3 assigns distinct
    // selectors to warm reset, link state and configuration error.
    static const UINT8 ss_features[8]={16,0,0,19,20,29,25,26};
    for(unsigned k=0;k<8;k++)if(st&(1u<<(16+k))){
        unsigned f=h->speed>=4?ss_features[k]:k<5?16+k:0;
        if(f&&!xctrl(h,0x123,f,port,0))return 0;
    }
    return 1;
}
// Wait on the same deadline queue as network and HID. A reset completion
// interrupt may arrive before its timer. Never shorten debounce or recovery.
enum { HUB_IDLE,HUB_DEBOUNCE,HUB_RESET,HUB_RECOVER };
static void hub_port(XSlot *h,unsigned j,UINT32 st){
    XHost *hc=h->host;
    HubPort *p=hub_ports(h)+j;
    unsigned route=usb_child(h->route,j),bit=1u<<j;
    if(!route)return;
    XSlot *child=xfind(hc,h->port,route);
    if((st&0x10000)||!(st&1)||(st&8)||(child&&!(st&2))){
        if(child)retire_branch(h->host,h->port,route);
        if(hc->address_hub==h&&hc->address_port==j)xrelease_address(hc);
        *p=(HubPort){0};h->waiting&=~bit;
        if(st&0x10000){hc->changes++;hc->last_port=h->port;hc->last_connected=st&1;}
        if(!(st&1)||(st&8))return;
        child=NULL;
    }
    if(child)return;
    UINT64 now=ticks();
    if(p->phase==HUB_IDLE){
        p->phase=HUB_DEBOUNCE;p->due=now+ticks_ms(100);
        return;
    }
    if(now<p->due&&p->phase!=HUB_RESET)return;
    if(p->phase==HUB_RESET){
        if((st&18)!=2){
            if(now<p->due)return;
            if(++p->tries>=20){xrelease_address(hc);*p=(HubPort){0};return;}
            p->due=now+ticks_ms(10);return;
        }
        p->phase=HUB_RECOVER;p->due=now+ticks_ms(10);
        return;
    }
    // USB devices share address zero from reset through Address Device.
    // Debounce all ports concurrently but allow only one reset at a time.
    // xbind completes synchronously on the controller's event thread.
    if(p->phase==HUB_DEBOUNCE&&hc->address_port)return;
    if(p->phase==HUB_RECOVER)xrelease_address(hc);
    unsigned index=xfree_index(hc);
    if(index>=hc->slots){h->waiting|=bit;*p=(HubPort){0};return;}
    if(p->phase==HUB_DEBOUNCE){
        *p=(HubPort){0};
        if(xctrl(h,0x323,4,j,0)&&!h->retiring){
            hc->address_hub=h;hc->address_port=j;
            p->phase=HUB_RESET;p->due=ticks()+ticks_ms(10);
        }
        return;
    }
    *p=(HubPort){0};
    if(h->retiring||(st&19)!=3)return;
    unsigned speed=h->speed>=4?4:(st&512)?2:(st&1024)?3:1;
    unsigned tt=usb_translator(h->tt,h->slot,h->speed,j,speed);
    xbind(hc,index,h->port,route,speed,tt);
}
static void xhub_service(XSlot *h){
    HubPort *ports=hub_ports(h);
    if(ports[0].due){
        if(ticks()<ports[0].due)return;
        ports[0].due=0;h->changes|=(2u<<h->ports)-2;
    }
    unsigned mask=h->changes;h->changes=0;
    if(mask&1){
        if(!xctrl(h,0xa0,0,0,4))goto failed;
        unsigned changes=h->data[2];
        for(unsigned i=0;i<2;i++)if((changes>>i)&1)
            if(!xctrl(h,0x120,i,0,0))goto failed;
    }
    for(unsigned j=1;j<=h->ports&&!h->retiring;j++){
        if(!(mask&(1u<<j))&&(!ports[j].due||ticks()<ports[j].due))continue;
        UINT32 st;
        if(!hub_status(h,j,&st))goto failed;
        if(!h->retiring)hub_port(h,j,st);
    }
    if(!h->retiring&&!h->pending)xinput_post(h);
    return;
failed:
    // A failed status endpoint cannot tell us which children are still live.
    retire_branch(h->host,h->port,h->route);
}
