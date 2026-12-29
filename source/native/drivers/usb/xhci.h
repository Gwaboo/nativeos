// xHCI root ports and bounded hub trees. IRQs wake core 0, which drains the event ring,
// debounces connections and frees device DMA only after Disable Slot.
static void desktop_key(unsigned,unsigned);
#include "keyboard.h"
#include "config.h"
#include "hid.h"
typedef struct MouseInput MouseInput;
typedef volatile UINT32 XTrb[4];
typedef struct {XTrb *p;unsigned tail,cycle;} XRing;
enum {X_MOUNTS=8}; // Filesystem volume names are independent of controller slots.
typedef struct XHost XHost;
typedef struct XSlot {
    XHost *host;
    struct UsbAudio *audio;
    unsigned diag,slot,port,speed,vid,pid,cls,protocol,in,out,ready,keys;
    UINT64 capacity;
    UINT32 sector_size,tag;
    unsigned phase,sense,stalls,writable,ejected,protection,cache,mode;
    unsigned failed_io,failed_phase,failed_lba,failed_result,writes,slowest;
    UINT8 *input,*output,*data;
    XRing ep0,rx,tx;
    UINT64 pending;
    unsigned retiring,packet,route,tt,ports,changes,waiting;
    BootKeyboard keyboard;
    unsigned iface,led_sent;
    MouseInput *mouse;
    UINT64 led_pending;
} XSlot;
// The xHC can address at most 32 contexts of 64 bytes. Store the CPU-only
// record after that range and release the page last on successful removal.
enum { SLOT_RECORD=32*64 };
_Static_assert(SLOT_RECORD+sizeof(XSlot)<=4096,"slot page overflow");
typedef struct {UINT64 due;unsigned waiting;} RootPort;
struct XHost {
    Device *dev;
    volatile UINT8 *cap,*op,*db,*intr;
    unsigned ports,slots,stride,head,cycle,state,used,code;
    unsigned mode,changes,attached,removed,quarantined,last_port,last_connected;
    UINT64 seen,due;
    RootPort *root;
    XRing command;
    XTrb *events;
    UINT64 *dcbaa;
    XSlot **slots_used,*address_hub;
    unsigned address_port;
};
static XHost *xhosts;
static unsigned xhost_count;
static XHost *xhost_for(const Device *d){
    for(unsigned i=0;i<xhost_count;i++)if(xhosts[i].dev==d)return xhosts+i;
    return NULL;
}
// Hub-only state lives in the slot's existing page, between the control
// response and the change bitmap. No extra allocation on HID or disk slots.
typedef struct {UINT64 due;unsigned phase,tries;} HubPort;
static HubPort *hub_ports(XSlot *s){return (void *)(s->data+1024);}
_Static_assert((USB_HUB_PORTS+1)*sizeof(HubPort)<=2048,"hub page layout");
static void xwr(volatile UINT8 *p,unsigned off,UINT32 val){*(volatile UINT32 *)(p+off)=val;}
static void xaddr(volatile UINT8 *p,unsigned off,UINT64 val){
    xwr(p,off,val);xwr(p,off+4,val>>32);
}
static int xwait(volatile UINT8 *p,unsigned off,UINT32 mask,UINT32 want){
    UINT64 t=ticks();
    do{
        UINT32 x=mm32(p,off);
        if(x==0xffffffff)return 0;
        if((x&mask)==want)return 1;
        __asm__ volatile("pause");
    }while(ticks()-t<hz);
    return 0;
}
static void *xpage(unsigned n){
    UINT8 *p=(void *)(UINTN)pages_get(n,1);
    if(p)zero(p,n*4096);
    return p;
}
static void *xtable(LinePage *tables,unsigned bytes){
    void *p=line_take(tables,bytes);
    return p?p:xpage((bytes+4095)/4096);
}
static int xring(XRing *r){
    r->p=xpage(1);r->cycle=1;
    return r->p!=NULL;
}
static UINT64 xpush(XRing *r,UINT64 ptr,unsigned len,unsigned flags){
    volatile UINT32 *p=r->p[r->tail++];
    p[0]=ptr;p[1]=ptr>>32;p[2]=len;fence();p[3]=flags|r->cycle;
    if(r->tail==255){
        volatile UINT32 *link=r->p[255];link[0]=(UINTN)r->p;link[1]=0;link[2]=0;
        fence();link[3]=(6<<10)|2|r->cycle;r->cycle^=1;r->tail=0;
    }
    fence();return (UINTN)p;
}
static volatile UINT8 *xport(XHost *hc,unsigned port){
    return hc->op+0x400+(port-1)*16;
}
static unsigned xfree_index(XHost *hc){
    unsigned i=0;
    while(i<hc->used&&hc->slots_used[i])i++;
    return i;
}
static XSlot *xfind(XHost *hc,unsigned port,unsigned route){
    for(unsigned i=0;i<hc->used;i++){
        XSlot *s=hc->slots_used[i];
        if(s&&s->port==port&&s->route==route)return s;
    }
    return NULL;
}
static void retire_branch(XHost *hc,unsigned root,unsigned route){
    for(unsigned i=0;i<hc->used;i++){
        XSlot *s=hc->slots_used[i];
        if(!s)continue;
        if(s->port==root&&!s->retiring&&usb_branch(route,s->route)){
            if(hc->address_hub==s)hc->address_hub=NULL;
            s->retiring=1;s->pending=0;s->ready=0;
        }
    }
    hc->due=1;
}
// PORTSC has mixed access types. Preserve power, indicators and wake enables,
// never echo PED (write one to disable) or strobe a link change.
static void xclear(volatile UINT8 *reg,UINT32 st){
    if(st&0xfe0000){
        xwr(reg,0,st&(0xe000e00u|0xfe0000u));
        (void)mm32(reg,0);
    }
}
static void xchange(XHost *hc,unsigned port){
    if(!port||port>hc->ports)return;
    volatile UINT8 *reg=xport(hc,port);
    UINT32 st=mm32(reg,0);
    if(st==0xffffffff)return;
    xclear(reg,st);
    if(hc->state!=10||!(st&(1u<<17)))return;
    hc->changes++;hc->last_port=port;hc->last_connected=st&1;
    // A quick replug can produce just one latched change with CCS already set.
    retire_branch(hc,port,0);
    hc->root[port].waiting=0;
    hc->root[port].due=(st&1)?ticks()+hz/10:0;
    hc->due=1;
}
#include "pointer.h"
static void xinput_post(XSlot *s){
    XHost *hc=s->host;
    XRing *ring=s->mouse?&s->tx:&s->rx;
    UINT8 *buf=s->data+(s->cls==9?3072:KEY_DATA);
    s->pending=xpush(ring,(UINTN)buf,s->packet,(1<<10)|32|4);
    xwr(hc->db,s->slot*4,s->in);
}
// Asynchronous HID SET_REPORT. Keep OUT data separate from interrupt IN.
static unsigned lock_leds=1;
static void xled(XSlot *s){
    XHost *hc=s->host;
    if(s->led_pending||s->led_sent==lock_leds||s->retiring||s->cls!=3||!(s->protocol&1))return;
    s->data[3072]=lock_leds;s->led_sent=lock_leds;
    UINT64 setup=0x02000921ULL|((UINT64)s->iface<<32)|(1ULL<<48);
    xpush(&s->ep0,setup,8,(2<<10)|64|(2<<16));
    xpush(&s->ep0,(UINTN)(s->data+3072),1,3<<10);
    s->led_pending=xpush(&s->ep0,0,0,(4<<10)|32|(1<<16));
    xwr(hc->db,s->slot*4,1);
}
static void ui_locks(unsigned locks){
    lock_leds=locks;
    for(unsigned j=0;j<xhost_count;j++){
        XHost *hc=xhosts+j;
        for(unsigned i=0;i<hc->used;i++)if(hc->slots_used[i]&&hc->slots_used[i]->ready)xled(hc->slots_used[i]);
    }
}
static void ua_event(XSlot *,UINT64,unsigned,unsigned);
static void xinput_event(XHost *hc,UINT64 ptr,unsigned slot,unsigned result,unsigned left){
    for(unsigned i=0;i<hc->used;i++){
        XSlot *s=hc->slots_used[i];
        if(!s)continue;
        if(s->slot!=slot||!ptr||s->retiring)continue;
        if(s->audio){ua_event(s,ptr,result,left);return;}
        if(s->led_pending==ptr){
            if(result==1){s->led_pending=0;xled(s);}
            return;
        }
        if(s->pending!=ptr){
            if(s->mouse&&s->ready)mouse_input(s,ptr,result,left);
            continue;
        }
        s->pending=0;
        if((result!=1&&result!=13)||left>s->packet){
            s->ready=0;s->diag=result;
            if(s->cls==9)retire_branch(hc,s->port,s->route);
            return;
        }
        unsigned got=s->packet-left;
        if(s->cls==9){
            if(got)s->changes|=s->data[3072]|(got>1?s->data[3073]<<8:0);
            hc->due=1;
            return; // Re-arm after class requests acknowledge all changes.
        }
        if(got==8)s->keys+=keyboard_report(&s->keyboard,s->data+KEY_DATA,ticks(),hz);
        xinput_post(s);return;
    }
}
static unsigned xevent_limit(XHost *hc,UINT64 target,unsigned type,unsigned *slot,unsigned *residual,UINT64 limit){
    UINT64 t=ticks();
    for(unsigned scanned=0;scanned<256;){
        volatile UINT32 *p=hc->events[hc->head];
        if((p[3]&1)!=hc->cycle){
            if(!target||ticks()-t>limit)return 0;
            __asm__ volatile("pause");continue;
        }
        fence();
        UINT64 ptr=p[0]|((UINT64)p[1]<<32);
        unsigned kind=p[3]>>10&63,id=p[3]>>24,status=p[2],result=status>>24;
        if(++hc->head==256){hc->head=0;hc->cycle^=1;}
        if(kind==34)xchange(hc,(unsigned)(ptr>>24)&255);
        // Clear EINT and any latched IP before releasing event-handler busy.
        if(hc->mode){
            xwr(hc->op,4,8);
            if(mm32(hc->intr,0)&1)xwr(hc->intr,0,3);
        }
        xaddr(hc->intr,24,(UINTN)&hc->events[hc->head]|8);
        scanned++;
        if(target&&ptr==target&&kind==type){
            if(slot)*slot=id;
            if(residual)*residual=status&0xffffff;
            hc->code=result;return result;
        }
        if(kind==32)xinput_event(hc,ptr,id,result,status&0xffffff);
    }
    return 0;
}
static unsigned xevent(XHost *hc,UINT64 target,unsigned type,unsigned *slot,unsigned *residual){
    return xevent_limit(hc,target,type,slot,residual,hz/2);
}
static int xcommand(XHost *hc,unsigned flags,UINT64 input,unsigned *id){
    UINT64 p=xpush(&hc->command,input,0,flags);
    xwr(hc->db,0,0);
    return xevent(hc,p,33,id,NULL)==1;
}
static int xcmd(XHost *hc,unsigned type,unsigned slot,UINT64 input,unsigned *id){
    return xcommand(hc,(type<<10)|(slot<<24),input,id);
}
static int xstart(XHost *hc,Device *d){
    hc->state=1;hc->dev=d;
    volatile UINT8 *p=mapped(d,0,0x500);
    if(!p||p[0]<32||(p[0]&3)||(mm32(p,0)>>24)!=1)return 0;
    hc->cap=p;hc->op=p+p[0];
    UINT32 h=mm32(p,4),h2=mm32(p,8),hcc=mm32(p,16);
    hc->ports=h>>24;hc->slots=h&255;
    hc->stride=hcc&4?64:32;
    unsigned db=mm32(p,20)&~3u,rt=mm32(p,24)&~31u,off=(hcc>>16)*4;
    UINT64 n=d->length[0];
    if(!hc->ports||!hc->slots||!db||!rt||db+4ULL*(hc->slots+1)>n||
       rt+64ULL>n||p[0]+0x400+16*hc->ports>n)return 0;
    hc->db=p+db;hc->intr=p+rt+32;
    hc->state=2;
    for(unsigned k=0;off&&k<128;k++){
        if(off+4ULL>n)return 0;
        UINT32 c=mm32(p,off);
        if((c&255)==1){
            // Request standard OS ownership. Never forcibly clear BIOS-owned.
            p[off+3]=1;
            if(!xwait(p,off,1<<16,0))return 0;
        }
        unsigned next=(c>>8)&255;
        if(!next){off=0;break;}
        off+=4*next;
    }
    if(off)return 0;
    hc->state=3;
    if(!xwait(hc->op,4,2048,0))return 0;
    xwr(hc->op,0,0);
    if(!xwait(hc->op,4,1,1))return 0;
    xwr(hc->op,0,2);waitms(1);
    if(!xwait(hc->op,0,2,0)||!xwait(hc->op,4,2048,0)||!(mm32(hc->op,8)&1))return 0;
    hc->state=4;
    // The DCBAA, event ring segment table and scratchpad pointer array
    // have the same lifetime. Rings and scratch buffers stay page-aligned.
    LinePage tables={xpage(1),0};
    hc->dcbaa=line_take(&tables,(hc->slots+1)*sizeof(UINT64));
    hc->events=xpage(1);hc->cycle=1;
    UINT64 *erst=line_take(&tables,16);
    hc->slots_used=xtable(&tables,hc->slots*sizeof(*hc->slots_used));
    hc->root=xtable(&tables,(hc->ports+1)*sizeof(*hc->root));
    if(!hc->dcbaa||!hc->events||!erst||!hc->slots_used||!hc->root||!xring(&hc->command))return 0;
    unsigned scratch=((h2>>27)&31)|((h2>>16)&0x3e0);
    if(scratch){
        if(scratch>512)return 0;
        UINT64 *list=line_take(&tables,scratch*sizeof(UINT64));
        if(!list)list=xpage(1);
        UINT8 *pool=xpage(scratch);
        if(!list||!pool)return 0;
        for(unsigned i=0;i<scratch;i++)list[i]=(UINTN)(pool+4096*i);
        hc->dcbaa[0]=(UINTN)list;
    }
    erst[0]=(UINTN)hc->events;erst[1]=256;
    pci_write16(d->key,4,pci_read(d->key,4)|6);
    if((pci_read(d->key,4)&6)!=6)return 0;
    xwr(hc->op,0x38,hc->slots);xaddr(hc->op,0x30,(UINTN)hc->dcbaa);
    xaddr(hc->op,0x18,(UINTN)hc->command.p|1);
    xwr(hc->intr,8,1);xaddr(hc->intr,24,(UINTN)hc->events);
    fence();xaddr(hc->intr,16,(UINTN)erst);
    if(clock_ready)hc->mode=device_vector(d,VECTOR_USB);
    if(hc->mode){
        unmask_device_vector(d,hc->mode);
        xwr(hc->intr,4,0); // one event can wake the idle CPU immediately
        xwr(hc->intr,0,3);
    }
    hc->state=5;xwr(hc->op,0,hc->mode?5:1);
    if(!xwait(hc->op,4,1,0)||!xcmd(hc,23,0,0,NULL))return 0;
    hc->state=6;return 1;
}
static int xctrl(XSlot *s,unsigned req,unsigned val,unsigned index,unsigned len){
    XHost *hc=s->host;
    UINT64 setup=req|((UINT64)val<<16)|((UINT64)index<<32)|((UINT64)len<<48);
    unsigned input=len&&(req&128);
    unsigned transfer=len?(input?3u:2u):0;
    xpush(&s->ep0,setup,8,(2<<10)|64|(transfer<<16));
    if(len)xpush(&s->ep0,(UINTN)s->data,len,(3<<10)|(input<<16));
    UINT64 p=xpush(&s->ep0,0,0,(4<<10)|32|(input?0:1<<16));
    xwr(hc->db,s->slot*4,1);
    return xevent(hc,p,32,NULL,NULL)==1;
}
static void xendpoint(XSlot *s,XRing *r,unsigned ep,unsigned type,unsigned bytes,unsigned interval){
    XHost *hc=s->host;
    UINT32 *ctx=(void *)(s->input+hc->stride*(ep+1));
    ctx[0]=interval<<16;ctx[1]=(bytes<<16)|(type<<3)|(3<<1);
    ctx[2]=(UINTN)r->p|1;ctx[3]=0;
    ctx[4]=type==7?(bytes<<16)|8:8;
}
static UINT32 *xcontext(XSlot *s,unsigned first,unsigned second){
    XHost *hc=s->host;
    zero(s->input,4096);
    unsigned last=first>second?first:second;
    UINT32 *c=(void *)s->input,*slot=(void *)(s->input+hc->stride);
    c[1]=1|(1u<<first)|(1u<<second);
    slot[0]=s->route|(s->speed<<20)|(last<<27);slot[1]=s->port<<16;slot[2]=s->tt;
    return slot;
}
#include "audio.h"
#include "bind_hid.h"
#include "mass_storage.h"
static int xconfigure(XSlot *s){
    XHost *hc=s->host;
    UINT8 *a=s->data;
    if(!xctrl(s,0x680,0x200,0,9)||a[0]!=9||a[1]!=2)return 0;
    unsigned n=u16le(a+2),cfg=a[5];
    if(n<18||n>4096||!cfg||!xctrl(s,0x680,0x200,0,n))return 0;
    UsbConfig config;
    if(!usb_config(&config,a,n,s->speed,s->route))return 0;
    UsbInterface f=config.function;
    if(!f.cls){s->cls=3;return xhid(s,&config,cfg);}
    s->cls=f.cls;s->in=f.in;s->out=f.out;s->protocol=f.protocol;
    if(s->cls==1)return ua_bind(s,config.audio,cfg);
    if(!xring(&s->rx))return 0;
    if(s->cls==9)s->packet=f.bytes<2?f.bytes:2;
    else if(!xring(&s->tx))return 0;
    unsigned think=0,delay=0;
    if(s->cls==9){
        if(!xctrl(s,0x900,cfg,0,0))return 0;
        unsigned ss=s->speed>=4;
        if(ss&&!xctrl(s,0xc20,usb_depth(s->route),0,0))return 0;
        if(!xctrl(s,0x6a0,ss?0x2a00:0x2900,0,ss?12:7)||
           a[1]!=(ss?0x2a:0x29)||!a[2]||a[2]>USB_HUB_PORTS||s->packet*8<=a[2])return 0;
        s->ports=a[2];delay=a[5]*2+20;
        if(s->speed==3)think=(a[3]>>5)&3;
    }
    UINT32 *slot=xcontext(s,s->in,s->out);
    if(s->cls==9){slot[0]|=1<<26;slot[1]|=s->ports<<24;slot[2]|=think<<16;}
    xendpoint(s,&s->rx,s->in,s->cls==8?6:7,f.bytes,f.interval);
    if(s->out)xendpoint(s,&s->tx,s->out,2,f.out_bytes,0);
    if(!xcmd(hc,12,s->slot,(UINTN)s->input,NULL))return 0;
    if(s->cls==9){
        for(unsigned j=1;j<=s->ports;j++)if(!xctrl(s,0x323,8,j,0))return 0;
        HubPort *ports=hub_ports(s);
        zero((UINT8*)ports,(s->ports+1)*sizeof(*ports));
        ports[0].due=ticks()+(UINT64)delay*hz/1000;hc->due=1;
        return 1;
    }
    if(!xctrl(s,0x900,cfg,0,0))return 0;
    waitms(50);return xcapacity(s);
}
static void xbind(XHost *hc,unsigned index,unsigned port,unsigned route,unsigned speed,unsigned tt){
    if(index>=hc->slots||hc->slots_used[index])return;
    UINT8 *page=xpage(1);
    if(!page)return;
    XSlot *s=(void *)(page+SLOT_RECORD);
    s->host=hc;s->output=page;
    hc->slots_used[index]=s;
    if(index==hc->used)hc->used++;
    hc->attached++;
    s->port=port;s->speed=speed;s->route=route;s->tt=tt;
    if(!s->speed||s->speed>5)return;
    s->input=xpage(1);s->data=xpage(1);
    if(!s->input||!s->output||!s->data||!xring(&s->ep0))return;
    unsigned id=0;
    if(!xcmd(hc,9,0,0,&id)||!id||id>hc->slots)return;
    s->slot=id;
    hc->dcbaa[s->slot]=(UINTN)s->output;
    UINT32 *ctl=(void *)s->input,*slot=(void *)(s->input+hc->stride);
    ctl[1]=3;slot[0]=route|(s->speed<<20)|(1<<27);slot[1]=port<<16;slot[2]=tt;
    unsigned packet=s->speed>=4?512:s->speed==3?64:8;
    xendpoint(s,&s->ep0,1,4,packet,0);
    if(!xcmd(hc,11,s->slot,(UINTN)ctl,NULL))return;
    waitms(5);
    if(s->retiring||!xctrl(s,0x680,0x100,0,8))return;
    if(s->speed==1&&s->data[7]!=8){
        unsigned m=s->data[7];if(m!=16&&m!=32&&m!=64)return;
        ctl[1]=2;
        cp(s->input+2*hc->stride,s->output+hc->stride,hc->stride);
        UINT32 *ep=(void *)(s->input+2*hc->stride);
        ep[1]=(ep[1]&65535)|(m<<16);
        if(!xcmd(hc,13,s->slot,(UINTN)ctl,NULL))return;
    }
    if(!xctrl(s,0x680,0x100,0,18)||s->data[0]!=18||s->data[1]!=1)return;
    s->vid=u16le(s->data+8);s->pid=u16le(s->data+10);
    if(!s->retiring)s->ready=xconfigure(s);
    xmount(s);
    if(!s->ready&&!s->diag&&hc->code!=1)s->diag=hc->code;
}
static void xattach(XHost *hc,unsigned port){
    volatile UINT8 *reg=xport(hc,port);
    UINT32 st=mm32(reg,0);
    if(!(st&1)||st==0xffffffff||xfind(hc,port,0))return;
    unsigned index=xfree_index(hc);
    if(index>=hc->slots){hc->root[port].waiting=1;return;}
    if(!(st&2)){
        xwr(reg,0,(st&0xe000e00)|16);
        if(!xwait(reg,0,16,0))return;
        waitms(20);st=mm32(reg,0);
        if((st&3)!=3)return;
    }
    xbind(hc,index,port,0,(st>>10)&15,0);
}
static void xdetach(XHost *hc,unsigned index){
    XSlot *s=hc->slots_used[index];
    unsigned id=s->slot;
    if(s->audio)ua_disconnect(s);
    if(s->mouse){panel.pointer=panel.buttons=0;desktop_mouse(panel.mx,panel.my,0,0);}
    for(unsigned i=0;i<X_MOUNTS;i++)if(s==usb_disk[i]){
        ws_usb_remove(i);usb_disk[i]=NULL;
    }
    s->pending=0;
    if(id&&!xcmd(hc,10,id,0,NULL)){
        // A timeout does not prove that the controller stopped bus mastering.
        // Never release those pages or reuse this entry until a controller reset.
        s->retiring=2; s->port=256;hc->quarantined++;return;
    }
    if(id){hc->dcbaa[id]=0;fence();}
    if(s->audio)for(unsigned in=0;in<2;in++)pages_put((UINTN)s->audio->stream[in].pipe.dma);
    pages_put((UINTN)s->input);
    pages_put((UINTN)s->data);pages_put((UINTN)s->ep0.p);
    pages_put((UINTN)s->rx.p);pages_put((UINTN)s->tx.p);
    hc->slots_used[index]=NULL;
    pages_put((UINTN)s->output);
    while(hc->used&&!hc->slots_used[hc->used-1])hc->used--;
    hc->removed++;
    for(unsigned j=0;j<hc->used;j++){
        XSlot *u=hc->slots_used[j];
        if(!u)continue;
        if(!u->retiring&&u->waiting){u->changes|=u->waiting;u->waiting=0;}
    }
    for(unsigned i=1;i<=hc->ports;i++)if(hc->root[i].waiting){
        hc->root[i].waiting=0;hc->root[i].due=ticks()+hz/10;
    }
}
// Disable Slot can itself drain a port-change event. Pick the deepest
// remaining device again after each command, including newly retired paths.
static void retire_slots(XHost *hc){
    for(;;){
        unsigned next=hc->used,depth=0;
        for(unsigned i=0;i<hc->used;i++){
            XSlot *s=hc->slots_used[i];
            if(!s||s->retiring!=1)continue;
            unsigned d=usb_depth(s->route);
            if(next==hc->used||d>depth){next=i;depth=d;}
        }
        if(next==hc->used)return;
        xdetach(hc,next);
    }
}
#include "hub.h"
static UINT64 xdelay(XHost *hc,UINT64 now,UINT64 delay){
    if(hc->state!=10)return delay;
    if(hc->seen!=usb_irqs)return 0;
    if(!hc->mode&&delay>hz/1000)delay=hz/1000;
    for(unsigned i=0;i<hc->used;i++){
        XSlot *s=hc->slots_used[i];
        if(!s)continue;
        if(s->ready&&!s->retiring)delay=remaining(now,delay,s->keyboard.due);
    }
    return remaining(now,delay,hc->due);
}
static void usb_events(XHost *hc){
    if(hc->state!=10)return;
    UINT64 now=ticks();
    if(hc->mode&&hc->seen==usb_irqs&&(!hc->due||now<hc->due))return;
    hc->seen=usb_irqs;
    xevent(hc,0,0,NULL,NULL);
    if(hc->due&&ticks()>=hc->due){
        retire_slots(hc);
        for(unsigned i=0;i<hc->used;i++){
            XSlot *s=hc->slots_used[i];
            if(!s)continue;
            if(s->cls==9&&s->ready&&!s->retiring)xhub_service(s);
        }
        // Hold root resets while an external port is using address zero.
        for(unsigned i=1;!hc->address_hub&&i<=hc->ports;i++)if(hc->root[i].due&&ticks()>=hc->root[i].due){
            hc->root[i].due=0;
            if(mm32(xport(hc,i),0)&(1u<<17))xchange(hc,i);
            else xattach(hc,i);
            break;
        }
        hc->due=0;
        for(unsigned i=1;!hc->address_hub&&i<=hc->ports;i++)
            if(hc->root[i].due&&(!hc->due||hc->root[i].due<hc->due))hc->due=hc->root[i].due;
        for(unsigned i=0;i<hc->used;i++){
            XSlot *s=hc->slots_used[i];
            if(!s)continue;
            if(s->retiring==1)hc->due=1;
            if(!s->ready||s->cls!=9||s->retiring)continue;
            HubPort *ports=hub_ports(s);
            if(!ports[0].due&&(s->changes||!s->pending))hc->due=1;
            for(unsigned j=0;j<=s->ports;j++)
                if(ports[j].due&&!(hc->address_hub&&ports[j].phase==HUB_DEBOUNCE)&&
                   (!hc->due||ports[j].due<hc->due))hc->due=ports[j].due;
        }
    }
    if((hc->events[hc->head][3]&1)==hc->cycle)hc->due=1;
}
static void xservice(XHost *hc){
    usb_events(hc);
    if(hc->state!=10)return;
    for(unsigned i=0;i<hc->used;i++){
        XSlot *s=hc->slots_used[i];
        if(!s)continue;
        if(s->ready&&!s->retiring&&s->keyboard.due)keyboard_tick(&s->keyboard,ticks(),hz);
    }
}
// A shared wake vector only increments usb_irqs. Each host observes that
// sequence independently and consumes only its own event ring on core 0.
static UINT64 usb_delay(UINT64 now,UINT64 delay){
    for(unsigned i=0;i<xhost_count&&delay;i++)delay=xdelay(xhosts+i,now,delay);
    return delay;
}
static void usb_service(void){
    for(unsigned i=0;i<xhost_count;i++)xservice(xhosts+i);
}
static void usb_online(void){
    if(xhosts)return;
    unsigned n=0;
    for(unsigned i=0;i<device_count;i++)if((devices[i].class_rev>>8)==0x0c0330)n++;
    if(!n)return;
    xhosts=xpage((n*sizeof(*xhosts)+4095)/4096);
    if(!xhosts)return;
    unsigned running=0;
    for(unsigned i=0;i<device_count;i++){
        Device *d=devices+i;
        if((d->class_rev>>8)!=0x0c0330)continue;
        XHost *hc=xhosts+xhost_count++;
        if(xstart(hc,d))running++;
    }
    if(!running)return;
    waitms(100);
    for(unsigned j=0;j<xhost_count;j++){
        XHost *hc=xhosts+j;
        if(hc->state!=6)continue;
        xevent(hc,0,0,NULL,NULL);
        for(unsigned i=1;i<=hc->ports;i++)xclear(xport(hc,i),mm32(xport(hc,i),0));
        hc->state=10;
        for(unsigned i=1;i<=hc->ports;i++)if(mm32(xport(hc,i),0)&1)xattach(hc,i);
        hc->due=1;
    }
    usb_service();
}
static void usb_quiesce(void){
    if(!xhost_count)return;
    extern void ws_end(void);
    ws_end();
    for(unsigned i=0;i<X_MOUNTS;i++)if(usb_disk[i])usb_eject(i);
    for(unsigned i=0;i<xhost_count;i++){
        XHost *hc=xhosts+i;
        if(hc->state<5)continue;
        xwr(hc->op,0,0);
        xwait(hc->op,4,1,1);
    }
}
