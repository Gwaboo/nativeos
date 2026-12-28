// xHCI root ports and one downstream hub tier. IRQs wake core 0, which drains the event ring,
// debounces connections and frees device DMA only after Disable Slot.
typedef volatile UINT32 XTrb[4];
typedef struct {XTrb *p;unsigned tail,cycle;} XRing;
enum {X_SLOTS=8};
typedef struct {
    unsigned diag,slot,port,speed,vid,pid,cls,protocol,in,out,ready,keys;
    UINT64 capacity;
    UINT32 sector_size,tag;
    unsigned phase,sense,stalls,writable,ejected,protection,cache,mode;
    unsigned failed_io,failed_phase,failed_lba,failed_result,writes,slowest;
    UINT8 *input,*output,*data;
    XRing ep0,rx,tx;
    UINT64 pending;
    unsigned retiring,packet,down,tt,ports,changes,waiting;
    UINT64 settle[16];
} XSlot;
static struct {
    Device *dev;
    volatile UINT8 *cap,*op,*db,*intr;
    unsigned ports,slots,stride,head,cycle,state,used,code;
    unsigned mode,changes,attached,removed,quarantined,last_port,last_connected;
    UINT64 seen,due,deadline[256];
    UINT8 waiting[256];
    XRing command;
    XTrb *events;
    UINT64 *dcbaa;
    XSlot slots_used[X_SLOTS];
} xc;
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
static volatile UINT8 *xport(unsigned port){
    return xc.op+0x400+(port-1)*16;
}
static XSlot *xfind(unsigned port,unsigned down){
    for(unsigned i=0;i<xc.used;i++)
        if(xc.slots_used[i].port==port&&xc.slots_used[i].down==down)return xc.slots_used+i;
    return NULL;
}
// PORTSC has mixed access types. Preserve power, indicators and wake enables,
// never echo PED (write one to disable) or strobe a link change.
static void xclear(volatile UINT8 *reg,UINT32 st){
    if(st&0xfe0000){
        xwr(reg,0,st&(0xe000e00u|0xfe0000u));
        (void)mm32(reg,0);
    }
}
static void xchange(unsigned port){
    if(!port||port>xc.ports)return;
    volatile UINT8 *reg=xport(port);
    UINT32 st=mm32(reg,0);
    if(st==0xffffffff)return;
    xclear(reg,st);
    if(xc.state!=10||!(st&(1u<<17)))return;
    xc.changes++;xc.last_port=port;xc.last_connected=st&1;
    // A quick replug can produce just one latched change with CCS already set.
    for(unsigned i=0;i<xc.used;i++){
        XSlot *s=xc.slots_used+i;
        if(s->port==port){s->retiring=1;s->pending=0;s->ready=0;}
    }
    xc.waiting[port]=0;
    xc.deadline[port]=(st&1)?ticks()+hz/10:0;
    xc.due=1;
}
static void xinput_post(XSlot *s){
    s->pending=xpush(&s->rx,(UINTN)(s->data+(s->cls==9?3072:0)),s->packet,(1<<10)|32|4);
    xwr(xc.db,s->slot*4,s->in);
}
static void xmouse(XSlot *s){
    if(!panel.pointer){panel.mx=screen.width/2;panel.my=screen.height/2;}
    panel.pointer=1;
    panel.mx+=(int8_t)s->data[1];panel.my+=(int8_t)s->data[2];
    if(panel.mx<0)panel.mx=0;
    if(panel.my<0)panel.my=0;
    if((unsigned)panel.mx>=screen.width)panel.mx=screen.width-1;
    if((unsigned)panel.my>=screen.height)panel.my=screen.height-1;
    panel.buttons=s->data[0]&7;
    s->keys++;panel_draw(&panel);
}
static void xinput_event(UINT64 ptr,unsigned slot,unsigned result,unsigned left){
    for(unsigned i=0;i<xc.used;i++){
        XSlot *s=xc.slots_used+i;
        if(s->slot!=slot||s->pending!=ptr||!ptr)continue;
        s->pending=0;
        if((result!=1&&result!=13)||left>s->packet){s->ready=0;s->diag=result;return;}
        unsigned got=s->packet-left;
        if(s->cls==9){
            if(got)s->changes|=s->data[3072]|(got>1?s->data[3073]<<8:0);
            xc.due=1;
            return; // Re-arm after class requests acknowledge all changes.
        }
        if(s->protocol==2&&got>=3)xmouse(s);
        // Only the local F1 (identify) and Escape (clear) actions are bound.
        if(s->protocol==1&&got==8)for(unsigned j=2;j<8;j++){
            if(s->data[j]==0x3a){lab_display(2);s->keys++;}
            if(s->data[j]==0x29){lab_display(3);s->keys++;}
        }
        zero(s->data,8);xinput_post(s);return;
    }
}
static unsigned xevent_limit(UINT64 target,unsigned type,unsigned *slot,unsigned *residual,UINT64 limit){
    UINT64 t=ticks();
    for(unsigned scanned=0;scanned<256;){
        volatile UINT32 *p=xc.events[xc.head];
        if((p[3]&1)!=xc.cycle){
            if(!target||ticks()-t>limit)return 0;
            __asm__ volatile("pause");continue;
        }
        fence();
        UINT64 ptr=p[0]|((UINT64)p[1]<<32);
        unsigned kind=p[3]>>10&63,id=p[3]>>24,status=p[2],result=status>>24;
        if(++xc.head==256){xc.head=0;xc.cycle^=1;}
        if(kind==34)xchange((unsigned)(ptr>>24)&255);
        // Clear EINT and any latched IP before releasing event-handler busy.
        if(xc.mode){
            xwr(xc.op,4,8);
            if(mm32(xc.intr,0)&1)xwr(xc.intr,0,3);
        }
        xaddr(xc.intr,24,(UINTN)&xc.events[xc.head]|8);
        scanned++;
        if(target&&ptr==target&&kind==type){
            if(slot)*slot=id;
            if(residual)*residual=status&0xffffff;
            xc.code=result;return result;
        }
        if(kind==32)xinput_event(ptr,id,result,status&0xffffff);
    }
    return 0;
}
static unsigned xevent(UINT64 target,unsigned type,unsigned *slot,unsigned *residual){
    return xevent_limit(target,type,slot,residual,hz/2);
}
static int xcmd(unsigned type,unsigned slot,UINT64 input,unsigned *id){
    UINT64 p=xpush(&xc.command,input,0,(type<<10)|(slot<<24));
    xwr(xc.db,0,0);
    return xevent(p,33,id,NULL)==1;
}
static int xstart(Device *d){
    xc.state=1;xc.dev=d;
    volatile UINT8 *p=mapped(d,0,0x500);
    if(!p||p[0]<32||(p[0]&3)||(mm32(p,0)>>24)!=1)return 0;
    xc.cap=p;xc.op=p+p[0];
    UINT32 h=mm32(p,4),h2=mm32(p,8),hcc=mm32(p,16);
    xc.ports=h>>24;xc.slots=(h&255)>X_SLOTS?X_SLOTS:h&255;
    xc.stride=hcc&4?64:32;
    unsigned db=mm32(p,20)&~3u,rt=mm32(p,24)&~31u,off=(hcc>>16)*4;
    UINT64 n=d->length[0];
    if(!xc.ports||!xc.slots||!db||!rt||db+4ULL*(xc.slots+1)>n||
       rt+64ULL>n||p[0]+0x400+16*xc.ports>n)return 0;
    xc.db=p+db;xc.intr=p+rt+32;
    xc.state=2;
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
    xc.state=3;
    if(!xwait(xc.op,4,2048,0))return 0;
    xwr(xc.op,0,0);
    if(!xwait(xc.op,4,1,1))return 0;
    xwr(xc.op,0,2);waitms(1);
    if(!xwait(xc.op,0,2,0)||!xwait(xc.op,4,2048,0)||!(mm32(xc.op,8)&1))return 0;
    xc.state=4;
    xc.dcbaa=xpage(1);xc.events=xpage(1);xc.cycle=1;
    UINT64 *erst=xpage(1);
    if(!xc.dcbaa||!xc.events||!erst||!xring(&xc.command))return 0;
    unsigned scratch=((h2>>27)&31)|((h2>>16)&0x3e0);
    if(scratch){
        if(scratch>512)return 0;
        UINT64 *list=xpage(1);UINT8 *pool=xpage(scratch);
        if(!list||!pool)return 0;
        for(unsigned i=0;i<scratch;i++)list[i]=(UINTN)(pool+4096*i);
        xc.dcbaa[0]=(UINTN)list;
    }
    erst[0]=(UINTN)xc.events;erst[1]=256;
    pci_write16(d->key,4,pci_read(d->key,4)|6);
    if((pci_read(d->key,4)&6)!=6)return 0;
    xwr(xc.op,0x38,xc.slots);xaddr(xc.op,0x30,(UINTN)xc.dcbaa);
    xaddr(xc.op,0x18,(UINTN)xc.command.p|1);
    xwr(xc.intr,8,1);xaddr(xc.intr,24,(UINTN)xc.events);
    fence();xaddr(xc.intr,16,(UINTN)erst);
    if(clock_ready)xc.mode=device_vector(d,VECTOR_USB);
    if(xc.mode){
        unmask_device_vector(d,xc.mode);
        xwr(xc.intr,4,0); // one event can wake the idle CPU immediately
        xwr(xc.intr,0,3);
    }
    xc.state=5;xwr(xc.op,0,xc.mode?5:1);
    if(!xwait(xc.op,4,1,0)||!xcmd(23,0,0,NULL))return 0;
    xc.state=6;return 1;
}
static int xctrl(XSlot *s,unsigned req,unsigned val,unsigned index,unsigned len){
    UINT64 setup=req|((UINT64)val<<16)|((UINT64)index<<32)|((UINT64)len<<48);
    xpush(&s->ep0,setup,8,(2<<10)|64|(len?3<<16:0));
    if(len)xpush(&s->ep0,(UINTN)s->data,len,(3<<10)|(1<<16));
    UINT64 p=xpush(&s->ep0,0,0,(4<<10)|32|(len?0:1<<16));
    xwr(xc.db,s->slot*4,1);
    return xevent(p,32,NULL,NULL)==1;
}
static void xendpoint(XSlot *s,XRing *r,unsigned ep,unsigned type,unsigned bytes,unsigned interval){
    UINT32 *ctx=(void *)(s->input+xc.stride*(ep+1));
    ctx[0]=interval<<16;ctx[1]=(bytes<<16)|(type<<3)|(3<<1);
    ctx[2]=(UINTN)r->p|1;ctx[3]=0;
    ctx[4]=type==7?(bytes<<16)|8:8;
}
#include "usb_bot.h"
extern void ws_usb_remove(unsigned);
extern int ws_usb_mount(unsigned);
static XSlot *usb_disk[X_SLOTS];
void *nt_pages(unsigned n){return (void*)(UINTN)pages_get(n,0);}
void nt_release(void *p){pages_put((UINTN)p);}
uint64_t nt_walltime(void){
    EFI_TIME t={0};
    if(!RT||!RT->GetTime||EFI_ERROR(RT->GetTime(&t,NULL))||t.Year<1970||t.Year>9999||
       !t.Month||t.Month>12||!t.Day||t.Day>31)return 0;
    unsigned y=t.Year-(t.Month<=2),mo=t.Month>2?t.Month-3:t.Month+9;
    uint64_t days=y*365+y/4-y/100+y/400+(153*mo+2)/5+t.Day-1-719468;
    return days*86400+t.Hour*3600+t.Minute*60+t.Second;
}
extern unsigned usb_writable(unsigned);
extern const char *usb_readonly_reason(unsigned);
extern int ws_usb_eject(unsigned);
uint32_t usb_capacity(unsigned i){
    return i<X_SLOTS&&usb_disk[i]?usb_disk[i]->capacity/512:0;
}
int usb_can_write(unsigned i){
    return i<X_SLOTS&&usb_disk[i]&&usb_disk[i]->writable&&!usb_disk[i]->retiring;
}
int usb_flush(unsigned i){
    if(!usb_can_write(i))return 0;
    XSlot *s=usb_disk[i];
    if(s->cache==2)return 1; // The drive explicitly reported WCE=0.
    int rc=bot_request(s,0x35,0,0,NULL);
    if(!rc)bot_sense(s);
    return rc==1;
}
// Fixed LUN and bounded READ/WRITE(10) transfers.
// DMA stays in the device's own page until the tag and residue are checked.
static int usb_transfer(unsigned drive,UINT32 sector,unsigned count,UINT8 *dst,int wr){
    XSlot *s=drive<X_SLOTS?usb_disk[drive]:NULL;
    if(!s||s->retiring||!s->ready||s->sector_size!=512||!count||
       (UINT64)sector+count>s->capacity/512)return 0;
    while(count){
        unsigned n=count>8?8:count;
        UINT64 start=ticks();
        int rc=bot_request(s,wr?0x2a:0x28,sector,n*512,dst);
        if(rc!=1){
            s->failed_phase=s->phase;
            s->failed_io=wr?2:1;s->failed_lba=sector;s->failed_result=rc?2:1;
            if(!rc)bot_sense(s);
            return 0;
        }
        if(wr){
            s->writes++;
            unsigned elapsed=(ticks()-start)/(hz/1000);
            if(elapsed>s->slowest)s->slowest=elapsed;
        }
        sector+=n;count-=n;dst+=n*512;
    }
    return 1;
}
int usb_blocks(unsigned i,uint32_t s,unsigned n,uint8_t *b){return usb_transfer(i,s,n,b,0);}
int usb_store(unsigned i,uint32_t s,unsigned n,const uint8_t *b){
    return usb_can_write(i)&&usb_transfer(i,s,n,(uint8_t*)b,1);
}
static int usb_eject(unsigned i){
    if(i>=X_SLOTS||!usb_disk[i]||!ws_usb_eject(i))return 0;
    usb_disk[i]->ejected=1;
    usb_disk[i]=NULL;
    return 1;
}
static void xmount(XSlot *s){
    if(s->retiring||s->cls!=8||s->sector_size!=512||!s->ready)return;
    for(unsigned i=0;i<X_SLOTS;i++)if(!usb_disk[i]){
        usb_disk[i]=s;
        if(!ws_usb_mount(i))usb_disk[i]=NULL;
        return;
    }
}
static int xconfigure(XSlot *s){
    UINT8 *a=s->data;
    if(!xctrl(s,0x680,0x200,0,9)||a[0]!=9||a[1]!=2)return 0;
    unsigned n=u16le(a+2),cfg=a[5];
    if(n<18||n>4096||!cfg||!xctrl(s,0x680,0x200,0,n))return 0;
    unsigned iface=0,m_in=0,m_out=0,interval=0;
    for(unsigned i=9;i+2<=n;){
        UINT8 *b=a+i;
        if(b[0]<2||i+b[0]>n)return 0;
        if(b[1]==4&&b[0]>=9){
            if(s->cls)break;
            if(!b[3]&&((b[5]==3&&b[6]==1&&(b[7]==1||b[7]==2))||(b[5]==8&&b[6]==6&&b[7]==80)||(b[5]==9&&!s->down))){
                iface=b[2];s->cls=b[5];s->protocol=b[7];
            }
        }else if(b[1]==5&&b[0]>=7&&s->cls){
            unsigned ep=(b[2]&15)*2+(b[2]>>7),size=u16le(b+4)&2047;
            if(ep<2||!size||size>1024)return 0;
            if((b[3]&3)==(s->cls!=8?3:2)){
                if(ep&1){s->in=ep;m_in=size;interval=b[6];}
                else if(s->cls==8){s->out=ep;m_out=size;}
            }
        }
        i+=b[0];
    }
    if(!s->cls||!s->in||(s->cls==8&&!s->out)||!xring(&s->rx))return 0;
    if(s->cls!=8){
        s->packet=s->cls==9?(m_in<2?m_in:2):s->protocol==1?8:(m_in<8?m_in:8);
        if(m_in<s->packet||(s->cls==3&&s->packet<3)||!interval)return 0;
        if(s->speed<3){
            unsigned t=interval;interval=3;
            while(t>1){t>>=1;interval++;}
        }else{if(interval>16)return 0;interval--;}
    }else{
        interval=0;
        if(!xring(&s->tx))return 0;
    }
    unsigned think=0,delay=0;
    if(s->cls==9){
        if(!xctrl(s,0x900,cfg,0,0))return 0;
        unsigned ss=s->speed>=4;
        if(ss&&!xctrl(s,0xc20,0,0,0))return 0;
        if(!xctrl(s,0x6a0,ss?0x2a00:0x2900,0,ss?12:7)||
           a[1]!=(ss?0x2a:0x29)||!a[2]||a[2]>15||s->packet*8<=a[2])return 0;
        s->ports=a[2];delay=a[5]*2+20;
        if(s->speed==3)think=(a[3]>>5)&3;
    }
    zero(s->input,4096);
    unsigned last=s->in>s->out?s->in:s->out;
    UINT32 *c=(void *)s->input,*slot=(void *)(s->input+xc.stride);
    c[1]=1|(1u<<s->in)|(1u<<s->out);
    slot[0]=s->down|(s->speed<<20)|(last<<27);slot[1]=s->port<<16;slot[2]=s->tt;
    if(s->cls==9){slot[0]|=1<<26;slot[1]|=s->ports<<24;slot[2]|=think<<16;}
    xendpoint(s,&s->rx,s->in,s->cls==8?6:7,m_in,interval);
    if(s->out)xendpoint(s,&s->tx,s->out,2,m_out,0);
    if(!xcmd(12,s->slot,(UINTN)c,NULL))return 0;
    if(s->cls==9){
        for(unsigned j=1;j<=s->ports;j++)if(!xctrl(s,0x323,8,j,0))return 0;
        waitms(delay);
        s->changes=(2u<<s->ports)-2;xc.due=1;
        return 1;
    }
    if(!xctrl(s,0x900,cfg,0,0))return 0;
    if(s->cls==8){waitms(50);return xcapacity(s);}
    if(!xctrl(s,0xb21,0,iface,0))return 0;
    if(s->retiring)return 0;
    zero(a,8);xinput_post(s);return 1;
}
static void xbind(unsigned index,unsigned port,unsigned down,unsigned speed,unsigned tt){
    if(index==xc.used)xc.used++;
    XSlot *s=&xc.slots_used[index];
    xc.attached++;
    s->port=port;s->speed=speed;s->down=down;s->tt=tt;
    if(!s->speed||s->speed>5)return;
    s->input=xpage(1);s->output=xpage(1);s->data=xpage(1);
    if(!s->input||!s->output||!s->data||!xring(&s->ep0))return;
    unsigned id=0;
    if(!xcmd(9,0,0,&id)||!id||id>xc.slots)return;
    s->slot=id;
    xc.dcbaa[s->slot]=(UINTN)s->output;
    UINT32 *ctl=(void *)s->input,*slot=(void *)(s->input+xc.stride);
    ctl[1]=3;slot[0]=down|(s->speed<<20)|(1<<27);slot[1]=port<<16;slot[2]=tt;
    unsigned packet=s->speed>=4?512:s->speed==3?64:8;
    xendpoint(s,&s->ep0,1,4,packet,0);
    if(!xcmd(11,s->slot,(UINTN)ctl,NULL))return;
    waitms(5);
    if(s->retiring||!xctrl(s,0x680,0x100,0,8))return;
    if(s->speed==1&&s->data[7]!=8){
        unsigned m=s->data[7];if(m!=16&&m!=32&&m!=64)return;
        ctl[1]=2;
        cp(s->input+2*xc.stride,s->output+xc.stride,xc.stride);
        UINT32 *ep=(void *)(s->input+2*xc.stride);
        ep[1]=(ep[1]&65535)|(m<<16);
        if(!xcmd(13,s->slot,(UINTN)ctl,NULL))return;
    }
    if(!xctrl(s,0x680,0x100,0,18)||s->data[0]!=18||s->data[1]!=1)return;
    s->vid=u16le(s->data+8);s->pid=u16le(s->data+10);
    if(!s->retiring)s->ready=xconfigure(s);
    xmount(s);
    if(!s->ready&&!s->diag&&xc.code!=1)s->diag=xc.code;
}
static void xattach(unsigned port){
    volatile UINT8 *reg=xport(port);
    UINT32 st=mm32(reg,0);
    if(!(st&1)||st==0xffffffff||xfind(port,0))return;
    unsigned index=0;
    while(index<xc.used&&xc.slots_used[index].port)index++;
    if(index>=xc.slots){xc.waiting[port]=1;return;}
    if(!(st&2)){
        xwr(reg,0,(st&0xe000e00)|16);
        if(!xwait(reg,0,16,0))return;
        waitms(20);st=mm32(reg,0);
        if((st&3)!=3)return;
    }
    xbind(index,port,0,(st>>10)&15,0);
}
static void xdetach(XSlot *s){
    unsigned id=s->slot;
    if(s->cls==3&&s->protocol==2){panel.pointer=panel.buttons=0;panel_draw(&panel);}
    for(unsigned i=0;i<X_SLOTS;i++)if(s==usb_disk[i]){
        ws_usb_remove(i);usb_disk[i]=NULL;
    }
    s->pending=0;
    if(id&&!xcmd(10,id,0,NULL)){
        // A timeout does not prove that the controller stopped bus mastering.
        // Never release those pages or reuse this entry until a controller reset.
        s->retiring=2; s->port=256;xc.quarantined++;return;
    }
    if(id){xc.dcbaa[id]=0;fence();}
    pages_put((UINTN)s->input);pages_put((UINTN)s->output);
    pages_put((UINTN)s->data);pages_put((UINTN)s->ep0.p);
    pages_put((UINTN)s->rx.p);pages_put((UINTN)s->tx.p);
    zero((UINT8*)s,sizeof(*s));
    while(xc.used&&!xc.slots_used[xc.used-1].port)xc.used--;
    xc.removed++;
    for(unsigned j=0;j<xc.used;j++){
        XSlot *u=xc.slots_used+j;
        if(!u->retiring&&u->waiting){u->changes|=u->waiting;u->waiting=0;}
    }
    for(unsigned i=1;i<=xc.ports;i++)if(xc.waiting[i]){
        xc.waiting[i]=0;xc.deadline[i]=ticks()+hz/10;
    }
}
#include "hub.h"
static UINT64 usb_delay(UINT64 now,UINT64 delay){
    if(xc.state!=10)return delay;
    if(xc.seen!=usb_irqs)return 0;
    return remaining(now,delay,xc.due);
}
static void usb_service(void){
    if(xc.state!=10)return;
    UINT64 now=ticks();
    if(xc.mode&&xc.seen==usb_irqs&&(!xc.due||now<xc.due))return;
    xc.seen=usb_irqs;
    xevent(0,0,NULL,NULL);
    if(xc.due&&ticks()>=xc.due){
        // Retire children before releasing their transaction translator.
        for(unsigned pass=0;pass<2;pass++)for(unsigned i=0;i<xc.used;i++){
            XSlot *s=xc.slots_used+i;
            if(s->retiring==1&&(pass||s->down))xdetach(s);
        }
        for(unsigned i=0;i<xc.used;i++){
            XSlot *s=xc.slots_used+i;
            if(s->cls==9&&s->ready&&!s->retiring)xhub_service(s);
        }
        // Process at most one new device per pass, then return to Ethernet.
        for(unsigned i=1;i<=xc.ports;i++)if(xc.deadline[i]&&ticks()>=xc.deadline[i]){
            xc.deadline[i]=0;
            if(mm32(xport(i),0)&(1u<<17))xchange(i);
            else xattach(i);
            break;
        }
        xc.due=0;
        for(unsigned i=1;i<=xc.ports;i++)
            if(xc.deadline[i]&&(!xc.due||xc.deadline[i]<xc.due))xc.due=xc.deadline[i];
        for(unsigned i=0;i<xc.used;i++){
            XSlot *s=xc.slots_used+i;
            if(s->retiring==1)xc.due=1;
            if(!s->ready||s->cls!=9||s->retiring)continue;
            if(s->changes||!s->pending)xc.due=1;
            for(unsigned j=1;j<=s->ports;j++)
                if(s->settle[j]&&(!xc.due||s->settle[j]<xc.due))xc.due=s->settle[j];
        }
    }
    if((xc.events[xc.head][3]&1)==xc.cycle)xc.due=1;
}
static void usb_online(void){
    Device *d=pci_class(0x0c0330);
    if(xc.state||!d||!xstart(d))return;
    waitms(100);
    xevent(0,0,NULL,NULL);
    for(unsigned i=1;i<=xc.ports;i++)xclear(xport(i),mm32(xport(i),0));
    xc.state=10;
    for(unsigned i=1;i<=xc.ports;i++)if(mm32(xport(i),0)&1)xattach(i);
    xc.due=1;
    usb_service();
}
extern unsigned usb_volume_type(unsigned);
static const char *usb_format(unsigned k){
    unsigned t=usb_volume_type(k);
    return t==1?"FAT12":t==2?"FAT16":t==3?"FAT32":t==4?"exFAT":t==5?"NTFS":"unknown";
}
static void usb_panel(void){
    unsigned list[X_SLOTS],count=0;
    for(unsigned j=0;j<xc.used;j++){
        XSlot *s=xc.slots_used+j;
        if(s->cls==8&&!s->retiring)list[count++]=j;
    }
    unsigned page=count>2?((ticks()/hz)/6)%((count+1)/2):0;
    for(unsigned row=2;row<=3;row++){
        unsigned index=page*2+row-2;
        panel.total[row]=panel.available[row]=0;
        panel.drive[row]=panel.state[row]=0;
        if(index>=count)continue;
        XSlot *s=xc.slots_used+list[index];
        panel.drive[row]=s->port;panel.total[row]=s->capacity;
        panel.state[row]=s->ejected?4:s->ready?2:1;
        for(unsigned k=0;k<X_SLOTS;k++)if(s==usb_disk[k]){
            if(volume_space(k+2,&panel.total[row],&panel.available[row])){
                panel.drive[row]=k+1;panel.state[row]=usb_writable(k)?3:0;
            }
        }
    }
}
static void usb_report(Report *r,int start){
    Device *d=pci_class(0x0c0330);
    volatile UINT8 *p=mapped(d,0,0x500);
    if(!p){SAY("No accessible xHCI controller\r\n");return;}
    unsigned n=mm32(p,4)>>24;
    if(!n||p[0]<32||(p[0]&3)||p[0]+0x400+16*n>d->length[0]){SAY("Invalid xHCI resources\r\n");return;}
    if(start)usb_online();
    SAY("xHCI ");bdf(r,d);SAY(" | ports ");DEC(n);
    if(xc.state==10)SAY(" | running");
    else if(!xc.state)SAY(" | passive");
    else{SAY(" | stopped at stage ");DEC(xc.state);}
    SAY(" | ");SAY(xc.mode==2?"MSI-X":xc.mode?"MSI":"no MSI");SAY(" IRQs ");DEC(usb_irqs);ENDL();
    SAY("Changes ");DEC(xc.changes);SAY(" | attached ");DEC(xc.attached);SAY(" | released ");DEC(xc.removed);
    if(xc.last_port){SAY(" | last port ");DEC(xc.last_port);SAY(xc.last_connected?" connected":" disconnected");}
    if(xc.quarantined){SAY(" | quarantined ");DEC(xc.quarantined);}
    ENDL();
    for(unsigned i=1;i<=n;i++){
        UINT32 st=mm32(p,p[0]+0x400+(i-1)*16);
        if(!(st&1))continue;
        SAY("  Port ");DEC(i);SAY(" speed ID ");DEC((st>>10)&15);
        if(xc.deadline[i])SAY(" settling");
        if(xc.waiting[i])SAY(" waiting for slot");
        for(unsigned j=0;j<xc.used;j++){
            XSlot *s=xc.slots_used+j;
            if(s->port!=i)continue;
            if(s->down){ENDL();SAY("    Hub port ");DEC(s->down);SAY(" speed ID ");DEC(s->speed);}
            SAY(" ");HEX(s->vid,4);SAY(":");HEX(s->pid,4);
            if(s->cls==3&&s->protocol==2){SAY(" mouse | reports ");DEC(s->keys);}
            else if(s->cls==3){SAY(" keyboard | local actions ");DEC(s->keys);}
            else if(s->cls==9){SAY(" hub | ports ");DEC(s->ports);}
            else if(s->cls==8){
                SAY(" storage | MiB ");DEC(s->capacity>>20);
                if(!s->ready||s->diag){SAY(" phase ");DEC(s->phase);SAY(" sense ");HEX(s->sense,6);}
                if(s->stalls){SAY(" recovered stalls ");DEC(s->stalls);}
                if(s->writes){SAY(" writes ");DEC(s->writes);SAY(" max ms ");DEC(s->slowest);}
                if(s->failed_io){
                    SAY(s->failed_io==2?" write":" read");SAY(" LBA ");DEC(s->failed_lba);
                    SAY(" stage ");DEC(s->failed_phase&15);
                    SAY(s->failed_result==1?" sense ":" transport ");HEX(s->failed_result==1?s->sense:s->diag,6);
                }
                for(unsigned k=0;k<X_SLOTS;k++)if(s==usb_disk[k]){
                    SAY(" /usb");if(k)DEC(k+1);SAY(usb_writable(k)?" read-write ":" read-only ");SAY(usb_format(k));
                    if(!usb_writable(k)){
                        SAY(" (");SAY(usb_readonly_reason(k));
                        if(!s->writable){
                            SAY(" | ");SAY(s->protection==2?"write protected":s->protection==1?"flush unsupported":"mode unknown");
                            SAY(" | mode ");HEX(s->mode,8);SAY(" sense ");HEX(s->sense,6);
                        }
                        SAY(")");
                    }else SAY(s->cache==2?" | write-through":" | sync");
                    uint64_t total=0,free_bytes=0;
                    if(volume_space(k+2,&total,&free_bytes)){
                        SAY(" | free ");DEC(free_bytes>>20);SAY(" / ");DEC(total>>20);SAY(" MiB");
                    }
                }
            }
            SAY(s->ejected?" ejected":s->ready?" ready":" unbound");if(s->diag){SAY(" code ");DEC(s->diag);}
        }
        ENDL();
    }
}

static void usb_quiesce(void){
    if(xc.state>=5){
        extern void ws_end(void);
        ws_end();
        for(unsigned i=0;i<X_SLOTS;i++)if(usb_disk[i])usb_eject(i);
        xwr(xc.op,0,0);
        xwait(xc.op,4,1,1);
    }
}
