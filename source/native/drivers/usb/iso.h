// A single packet per service interval. One transfer ring and one data
// page per direction. A completed TRB returns ownership of that slice.
enum { ISO_DEPTH=16, ISO_STRIDE=4096/ISO_DEPTH };
typedef struct {
    XRing *ring;
    UINT8 *dma;
    UINT64 trb[ISO_DEPTH];
    unsigned length[ISO_DEPTH],ep,queued,configured,fault;
} IsoPipe;
static int iso_open(XSlot *s,IsoPipe *q,unsigned ep,unsigned packet,unsigned interval,unsigned other){
    XHost *hc=s->host;
    if(s->retiring||q->fault||q->configured||ep<2||ep>31||packet>ISO_STRIDE||!packet)return 0;
    XRing *ring=ep&1?&s->rx:&s->tx;
    if(!ring->p&&!xring(ring))return 0;
    if(!q->dma)q->dma=xpage(1);
    if(!q->dma)return 0;
    zero((UINT8*)ring->p,4096);
    ring->tail=0;ring->cycle=1;
    *q=(IsoPipe){.ring=ring,.dma=q->dma,.ep=ep};
    UINT32 *slot=xcontext(s,ep,0);
    if(other>ep)slot[0]=(slot[0]&0x7ffffff)|(other<<27);
    UINT32 *ctx=(void *)(s->input+hc->stride*(ep+1));
    ctx[0]=interval<<16;
    ctx[1]=(packet<<16)|((ep&1?5u:1u)<<3); // Isochronous, CErr = 0
    ctx[2]=(UINTN)ring->p|1;
    ctx[4]=(packet<<16)|packet;
    if(!xcmd(hc,12,s->slot,(UINTN)s->input,NULL)){
        // A timed out command may have taken effect. Pin its storage.
        q->fault=1;return 0;
    }
    q->configured=1;
    return !s->retiring;
}
static int iso_close(XSlot *s,IsoPipe *q,unsigned other){
    if(!q->configured)return !q->fault;
    if(s->retiring)return 0;
    XHost *hc=s->host;
    volatile UINT32 *ctx=(void *)(s->output+hc->stride*q->ep);
    if((ctx[0]&7)==1){
        UINT64 stop=xpush(&hc->command,0,0,(15u<<10)|(q->ep<<16)|(s->slot<<24));
        xwr(hc->db,0,0);
        if(xevent(hc,stop,33,NULL,NULL)!=1)goto failed;
    }
    if(s->retiring)goto failed;
    UINT32 *slot=xcontext(s,0,0),*ctl=(void *)s->input;
    ctl[0]=1u<<q->ep;
    slot[0]|=(other?other:1u)<<27;
    if(!xcmd(hc,12,s->slot,(UINTN)ctl,NULL))goto failed;
    q->configured=0;q->queued=0;
    zero(q->dma,4096);
    return 1;
failed:
    q->fault=1;return 0;
}
static void iso_post(IsoPipe *q,unsigned i,unsigned bytes){
    UINTN addr=(UINTN)(q->dma+i*ISO_STRIDE);
    q->length[i]=bytes;
    // Schedule immediately on the next service interval. IOC on every
    // packet, ISP for variable-length IN packets. One TRB per TD.
    q->trb[i]=xpush(q->ring,addr,bytes,(5u<<10)|(1u<<31)|32|((q->ep&1)?4:0));
    q->queued++;
}
static int iso_complete(IsoPipe *q,UINT64 ptr,unsigned result,unsigned left,unsigned *bytes){
    if(!ptr||!q->configured)return -1;
    for(unsigned i=0;i<ISO_DEPTH;i++)if(q->trb[i]==ptr){
        q->trb[i]=0;q->queued--;
        if(left>q->length[i]||(result!=1&&(!(q->ep&1)||result!=13))||
           (!(q->ep&1)&&left))return -2;
        *bytes=q->length[i]-left;return (int)i;
    }
    return -1;
}
