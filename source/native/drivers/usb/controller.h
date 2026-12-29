// Controller registers, DMA rings and command completion. The event
// consumer forwards port and transfer events even with a parked caller.
static void xchange(XHost *,unsigned);
static void xinput_event(XHost *,UINT64,unsigned,unsigned,unsigned);
static void xwr(volatile UINT8 *p,unsigned off,UINT32 val){*(volatile UINT32 *)(p+off)=val;}
static void xaddr(volatile UINT8 *p,unsigned off,UINT64 val){
    xwr(p,off,val);xwr(p,off+4,val>>32);
}
static int xwait(volatile UINT8 *p,unsigned off,UINT32 mask,UINT32 want){
    return io_register(p+off,4,mask,want,hz,ticks_us(100));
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
// Reuse is allowed only after the previous endpoint has been dropped.
static int xring(XRing *r){
    if(r->p)zero((UINT8*)r->p,4096);
    else r->p=xpage(1);
    r->tail=0;r->cycle=1;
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
static void xkick(XSlot *s,unsigned ep){
    xwr(s->host->db,s->slot*4,ep);
}
static volatile UINT8 *xport(XHost *hc,unsigned port){
    return hc->op+0x400+(port-1)*16;
}
typedef struct {
    XHost *hc;
    UINT64 target;
    unsigned type,*slot,*residual;
} XCompletion;
// Only core 0 consumes the event ring. A parked caller lends its stack
// record until resume, so a different device can drain through its event.
struct XWait {
    XCompletion *target;
    XSlot *device;
    XWait *next;
    int result;
};
static int xcomplete(XCompletion *c,unsigned id,unsigned status){
    if(c->slot)*c->slot=id;
    if(c->residual)*c->residual=status&0xffffff;
    return status>>24?(int)(status>>24):IO_FAILED;
}
static int xroute(XHost *hc,UINT64 ptr,unsigned kind,unsigned id,unsigned status){
    for(XWait *w=hc->waits;w;w=w->next){
        XCompletion *c=w->target;
        if(c->target!=ptr||c->type!=kind)continue;
        if(!w->result){
            // A disconnect can precede a late transfer event in this batch.
            // Do not publish its residual to the cancelled caller.
            w->result=w->device&&w->device->retiring?IO_FAILED:xcomplete(c,id,status);
            io_again=1; // The owner may already have run in this pass.
        }
        return 1;
    }
    return 0;
}
static int xdrain(void *ctx){
    XCompletion *c=ctx;
    XHost *hc=c->hc;
    for(unsigned scanned=0;scanned<32;scanned++){
        volatile UINT32 *p=hc->events[hc->head];
        if((p[3]&1)!=hc->cycle)return IO_PENDING;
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
        if(c->target&&ptr==c->target&&kind==c->type){
            if((hc->events[hc->head][3]&1)==hc->cycle){hc->due=1;usb_more=1;}
            return xcomplete(c,id,status);
        }
        if((kind==32||kind==33)&&hc->waits&&xroute(hc,ptr,kind,id,status))continue;
        if(kind==32)xinput_event(hc,ptr,id,result,status&0xffffff);
    }
    // Interrupt moderation can coalesce more than one batch. A ready
    // descriptor must force another turn without waiting for a new IRQ.
    if((hc->events[hc->head][3]&1)==hc->cycle){hc->due=1;usb_more=1;}
    return IO_PENDING;
}
static int xmatched(void *ctx){
    XWait *w=ctx;
    // Retirement already woke this waiter. Leave the ring to the next
    // live consumer, including any late completions for the dead branch.
    if(w->device&&w->device->retiring)return IO_FAILED;
    int rc=w->result?w->result:xdrain(w->target);
    // Draining a port change can itself retire the branch.
    return w->device&&w->device->retiring?IO_FAILED:rc;
}
static unsigned xevent_limit(XHost *hc,UINT64 target,unsigned type,unsigned *slot,unsigned *residual,
                             UINT64 limit,XSlot *device){
    XCompletion c={hc,target,type,slot,residual};
    int rc=xdrain(&c);
    if(!target)return 0;
    if(!rc&&(!device||!device->retiring)){
        XWait w={&c,device,hc->waits,0};
        hc->waits=&w;
        rc=park_probe(xmatched,&w,NULL,ticks()+limit,hc->mode?ticks_ms(1):ticks_us(20));
        XWait **at=&hc->waits;
        while(*at!=&w)at=&(*at)->next;
        *at=w.next;
    }
    hc->code=rc>0&&(!device||!device->retiring)?(unsigned)rc:0;
    return hc->code;
}
// A timed-out endpoint may still own its data page. Detach the branch
// before anyone can post another transfer to the same DMA storage.
static unsigned xtransfer(XSlot *s,UINT64 target,unsigned *left,UINT64 limit){
    unsigned code=xevent_limit(s->host,target,32,NULL,left,limit,s);
    if(!code)retire_branch(s->host,s->port,s->route);
    return code;
}
static unsigned xevent(XHost *hc,UINT64 target,unsigned type,unsigned *slot,unsigned *residual){
    return xevent_limit(hc,target,type,slot,residual,ticks_ms(500),NULL);
}
static int xcommand(XHost *hc,XSlot *device,unsigned flags,UINT64 input,unsigned *id){
    unsigned code=0;
    io_lock(&hc->command_lock);
    // A timed-out command may still reference its input context. Do not
    // reuse the command ring or infer successful Disable Slot on this host.
    if(!hc->command_fault&&(!device||!device->retiring)){
        UINT64 p=xpush(&hc->command,input,0,flags);
        xwr(hc->db,0,0);
        code=xevent(hc,p,33,id,NULL);
        if(!code){
            hc->command_fault=1;
            if(device)retire_branch(hc,device->port,device->route);
        }
    }
    io_unlock(&hc->command_lock);
    return code==1;
}
static int xcmd(XHost *hc,unsigned type,unsigned slot,UINT64 input,unsigned *id){
    return xcommand(hc,NULL,(type<<10)|(slot<<24),input,id);
}
enum { X_RESET_EP=14, X_STOP_EP=15, X_SET_DEQUEUE=16 };
static int xep_command(XSlot *s,unsigned type,unsigned ep,UINT64 input){
    return xcommand(s->host,s,(type<<10)|(ep<<16)|(s->slot<<24),input,NULL)&&!s->retiring;
}
static int xstart(XHost *hc){
    Device *d=hc->dev;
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
    xwr(hc->op,0,2);io_delay(ticks_ms(1));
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
