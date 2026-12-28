// Direct root-port xHCI driver. Explicit startup only, no hubs, streams or
// arbitrary USB requests. All controller DMA remains allocated until reset.
typedef volatile UINT32 XTrb[4];
typedef struct {XTrb *p;unsigned tail,cycle;} XRing;
enum {X_SLOTS=8};
typedef struct {
    unsigned diag,slot,port,speed,vid,pid,cls,protocol,in,out,ready,keys;
    UINT64 capacity;
    UINT8 *input,*output,*data;
    XRing ep0,rx,tx;
    UINT64 pending;
} XSlot;
static struct {
    Device *dev;
    volatile UINT8 *cap,*op,*db,*intr;
    unsigned ports,slots,stride,head,cycle,state,used,code;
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
static void xkey_post(XSlot *s){
    s->pending=xpush(&s->rx,(UINTN)s->data,8,(1<<10)|32|4);
    xwr(xc.db,s->slot*4,s->in);
}
static void xkey_event(UINT64 ptr,unsigned slot,unsigned result){
    for(unsigned i=0;i<xc.used;i++){
        XSlot *s=xc.slots_used+i;
        if(s->slot!=slot||s->pending!=ptr||!ptr)continue;
        s->pending=0;
        if(result!=1){s->ready=0;return;}
        // Only the local F1 (identify) and Escape (clear) actions are bound.
        for(unsigned j=2;j<8;j++){
            if(s->data[j]==0x3a){lab_display(2);s->keys++;}
            if(s->data[j]==0x29){lab_display(3);s->keys++;}
        }
        zero(s->data,8);xkey_post(s);return;
    }
}
static unsigned xevent(UINT64 target,unsigned type,unsigned *slot,unsigned *residual){
    UINT64 t=ticks();
    for(unsigned scanned=0;scanned<256;){
        volatile UINT32 *p=xc.events[xc.head];
        if((p[3]&1)!=xc.cycle){
            if(!target||ticks()-t>hz/2)return 0;
            __asm__ volatile("pause");continue;
        }
        fence();
        UINT64 ptr=p[0]|((UINT64)p[1]<<32);
        unsigned kind=p[3]>>10&63,id=p[3]>>24,status=p[2],result=status>>24;
        if(++xc.head==256){xc.head=0;xc.cycle^=1;}
        xaddr(xc.intr,24,(UINTN)&xc.events[xc.head]|8);
        scanned++;
        if(target&&ptr==target&&kind==type){
            if(slot)*slot=id;
            if(residual)*residual=status&0xffffff;
            xc.code=result;return result;
        }
        if(kind==32)xkey_event(ptr,id,result);
    }
    return 0;
}
static void usb_service(void){
    if(xc.state==10)xevent(0,0,NULL,NULL);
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
    xc.state=5;xwr(xc.op,0,1);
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
static int xbulk(XSlot *s,int in,unsigned len){
    XRing *q=in?&s->rx:&s->tx;
    UINT64 p=xpush(q,(UINTN)s->data,len,(1<<10)|32|4);
    xwr(xc.db,s->slot*4,in?s->in:s->out);
    unsigned left=0,code=xevent(p,32,NULL,&left);
    if(code!=1&&code!=13)s->diag=code;
    return ((code==1||code==13)&&left<=len)?(int)(len-left):-1;
}
static int xcapacity(XSlot *s){
    // Read-only USB BOT, LUN 0. Clear initial unit attention with REQUEST
    // SENSE, then retry READ CAPACITY(10) once. No WRITE or media changes.
    UINT8 *a=s->data;
    for(unsigned tag=1;tag<=3;tag++){
        unsigned sense=tag==2,len=sense?18:8;
        zero(a,31);cp(a,(const UINT8*)"USBC",4);a[4]=tag;a[8]=len;
        a[12]=128;a[14]=sense?6:10;a[15]=sense?3:0x25;
        if(sense)a[19]=len;
        if(xbulk(s,0,31)!=31)return 0;
        int got=xbulk(s,1,len);
        if(got<0)return 0;
        UINT32 last=get32(a),size=get32(a+4);
        if(xbulk(s,1,13)!=13||!eq(a,(const UINT8*)"USBS",4)||u32le(a+4)!=tag||a[12]>1)return 0;
        if(sense||a[12])continue;
        if(got!=8||u32le(a+8)||last==0xffffffff||!size)return 0;
        s->capacity=((UINT64)last+1)*size;return 1;
    }
    return 0;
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
            if(!b[3]&&((b[5]==3&&b[6]==1&&b[7]==1)||(b[5]==8&&b[6]==6&&b[7]==80))){
                iface=b[2];s->cls=b[5];s->protocol=b[7];
            }
        }else if(b[1]==5&&b[0]>=7&&s->cls){
            unsigned ep=(b[2]&15)*2+(b[2]>>7),size=u16le(b+4)&2047;
            if(ep<2||!size||size>1024)return 0;
            if((b[3]&3)==(s->cls==3?3:2)){
                if(ep&1){s->in=ep;m_in=size;interval=b[6];}
                else if(s->cls==8){s->out=ep;m_out=size;}
            }
        }
        i+=b[0];
    }
    if(!s->cls||!s->in||(s->cls==8&&!s->out)||!xring(&s->rx))return 0;
    if(s->cls==3){
        if(m_in<8||!interval)return 0;
        if(s->speed<3){
            unsigned t=interval;interval=3;
            while(t>1){t>>=1;interval++;}
        }else{if(interval>16)return 0;interval--;}
    }else{
        interval=0;
        if(!xring(&s->tx))return 0;
    }
    zero(s->input,4096);
    unsigned last=s->in>s->out?s->in:s->out;
    UINT32 *c=(void *)s->input,*slot=(void *)(s->input+xc.stride);
    c[1]=1|(1u<<s->in)|(1u<<s->out);
    slot[0]=(s->speed<<20)|(last<<27);slot[1]=s->port<<16;
    xendpoint(s,&s->rx,s->in,s->cls==3?7:6,m_in,interval);
    if(s->out)xendpoint(s,&s->tx,s->out,2,m_out,0);
    if(!xcmd(12,s->slot,(UINTN)c,NULL)||!xctrl(s,0x900,cfg,0,0))return 0;
    if(s->cls==8)return xcapacity(s);
    if(!xctrl(s,0xb21,0,iface,0))return 0;
    zero(a,8);xkey_post(s);return 1;
}
static void xattach(unsigned port){
    volatile UINT8 *reg=xc.op+0x400+(port-1)*16;
    UINT32 st=mm32(reg,0);
    if(!(st&1)||xc.used>=xc.slots)return;
    if(!(st&2)){
        xwr(reg,0,(st&0xe00)|16);
        if(!xwait(reg,0,16,0))return;
        waitms(20);st=mm32(reg,0);
        if((st&3)!=3)return;
    }
    XSlot *s=&xc.slots_used[xc.used++];
    s->port=port;s->speed=(st>>10)&15;
    if(!s->speed||s->speed>5)return;
    s->input=xpage(1);s->output=xpage(1);s->data=xpage(1);
    if(!s->input||!s->output||!s->data||!xring(&s->ep0))return;
    if(!xcmd(9,0,0,&s->slot)||!s->slot||s->slot>xc.slots)return;
    xc.dcbaa[s->slot]=(UINTN)s->output;
    UINT32 *ctl=(void *)s->input,*slot=(void *)(s->input+xc.stride);
    ctl[1]=3;slot[0]=(s->speed<<20)|(1<<27);slot[1]=port<<16;
    unsigned packet=s->speed>=4?512:s->speed==3?64:8;
    xendpoint(s,&s->ep0,1,4,packet,0);
    if(!xcmd(11,s->slot,(UINTN)ctl,NULL))return;
    waitms(5);
    if(!xctrl(s,0x680,0x100,0,8))return;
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
    s->ready=xconfigure(s); if(!s->ready&&!s->diag)s->diag=xc.code;
}
static void usb_report(Report *r,int start){
    Device *d=pci_class(0x0c0330);
    volatile UINT8 *p=mapped(d,0,0x500);
    if(!p){SAY("No accessible xHCI controller\r\n");return;}
    unsigned n=mm32(p,4)>>24;
    if(!n||p[0]<32||(p[0]&3)||p[0]+0x400+16*n>d->length[0]){SAY("Invalid xHCI resources\r\n");return;}
    if(start&&!xc.state&&xstart(d)){
        waitms(100);
        for(unsigned i=1;i<=n;i++)xattach(i);
        xc.state=10;
    }
    SAY("xHCI ");bdf(r,d);SAY(" | ports ");DEC(n);
    if(xc.state==10)SAY(" | running");
    else if(!xc.state)SAY(" | passive");
    else{SAY(" | stopped at stage ");DEC(xc.state);}
    SAY(" | last completion ");DEC(xc.code);ENDL();
    for(unsigned i=1;i<=n;i++){
        UINT32 st=mm32(p,p[0]+0x400+(i-1)*16);
        if(!(st&1))continue;
        SAY("  Port ");DEC(i);SAY(" speed ID ");DEC((st>>10)&15);
        for(unsigned j=0;j<xc.used;j++){
            XSlot *s=xc.slots_used+j;
            if(s->port!=i)continue;
            SAY(" ");HEX(s->vid,4);SAY(":");HEX(s->pid,4);
            if(s->cls==3){SAY(" keyboard | local actions ");DEC(s->keys);}
            else if(s->cls==8){SAY(" storage | MiB ");DEC(s->capacity>>20);}
            SAY(s->ready?" ready":" unbound");if(!s->ready){SAY(" code ");DEC(s->diag);}
        }
        ENDL();
    }
}

static void usb_quiesce(void){
    if(xc.state>=5){
        xwr(xc.op,0,0);
        xwait(xc.op,4,1,1);
    }
}
