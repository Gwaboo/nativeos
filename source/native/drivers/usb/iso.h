// A single packet per service interval. One transfer ring and one data
// page per direction. A completed TRB returns ownership of that slice.
enum { ISO_DEPTH=16, ISO_STRIDE=4096/ISO_DEPTH };
typedef struct {
    XRing *ring;
    UINT8 *dma;
    UINT64 trb[ISO_DEPTH];
    unsigned length[ISO_DEPTH],ep,configured,fault;
} IsoPipe;
static int iso_open(XSlot *s,IsoPipe *q,unsigned ep,unsigned packet,unsigned interval,unsigned other){
    if(s->retiring||q->fault||q->configured||ep<2||ep>31||packet>ISO_STRIDE||!packet)return 0;
    XRing *ring=ep&1?&s->rx:&s->tx;
    if(!xring(s->host,ring))return 0;
    if(!q->dma)q->dma=xpage(s->host,1);
    if(!q->dma)return 0;
    *q=(IsoPipe){.ring=ring,.dma=q->dma,.ep=ep};
    xcontext(s,other,0);
    xendpoint(s,ring,ep,ep&1?X_ISO_IN:X_ISO_OUT,packet,interval);
    if(!xcommit_endpoints(s)){
        // A timed out command may have taken effect. Pin its storage.
        q->fault=1;return 0;
    }
    q->configured=1;
    return !s->retiring;
}
static int iso_close(XSlot *s,IsoPipe *q,unsigned other){
    if(!q->configured)return !q->fault;
    if(s->retiring)return 0;
    xcancel(q->ring);
    if(!xstop_endpoint(s,q->ring)||s->retiring)goto failed;
    xcontext(s,other,q->ep);
    if(!xcommit_endpoints(s))goto failed;
    channel_quiesce(&q->ring->channel);
    q->configured=0;
    zero(q->dma,4096);
    return 1;
failed:
    q->fault=1;return 0;
}
static void iso_post(IsoPipe *q,unsigned i,unsigned bytes){
    if(i>=ISO_DEPTH||bytes>ISO_STRIDE||q->trb[i]||!q->configured||q->fault||
       !channel_enqueue(&q->ring->channel))return;
    UINTN addr=(UINTN)(q->dma+i*ISO_STRIDE);
    q->length[i]=bytes;
    // Schedule immediately on the next service interval. IOC on every
    // packet, ISP for variable-length IN packets. One TRB per TD.
    q->trb[i]=xpush(q->ring,addr,bytes,(5u<<10)|(1u<<31)|32|((q->ep&1)?4:0));
}
static int iso_complete(IsoPipe *q,UINT64 ptr,unsigned result,unsigned left,unsigned *bytes){
    if(!ptr||!q->configured)return -1;
    for(unsigned i=0;i<ISO_DEPTH;i++)if(q->trb[i]==ptr){
        EngineChannel *c=&q->ring->channel;
        if(!channel_retire(c,channel_ticket(c)))return -1;
        q->trb[i]=0;
        if(left>q->length[i]||(result!=1&&(!(q->ep&1)||result!=13))||
           (!(q->ep&1)&&left))return -2;
        *bytes=q->length[i]-left;return (int)i;
    }
    return -1;
}
