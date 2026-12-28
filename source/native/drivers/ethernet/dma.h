typedef struct {volatile UINT32 flags;UINT32 aux;UINT64 buf;} Desc;
#define NR 256
#define RX_BYTES 1522
#define NT 8
// Each slot stays in one physical page and owns complete cache lines.
// Software retains its own pointers. Never dereference a device-written address.
typedef struct {
    Desc r[NR],t[NT];
    UINT8 *in[NR],*out[NT];
    UINT8 reserved[8192-(sizeof(Desc)+sizeof(UINT8 *))*(NR+NT)];
    UINT8 slots[NR+NT][2048];
} Area;
_Static_assert(sizeof(Desc)==16 && sizeof(Area)%4096==0,"ring alignment");
_Static_assert(256+RX_BYTES<=2048 && 2048%CACHE_LINE==0,"DMA payload bounds");
static Area *ring;
static UINT32 bar;
static unsigned rd,wr,frames,dropped,overflows,sent;
static unsigned rx_held,dma_coherent,swaps,flush_lines,tx_busy;
#define R8(n) (*(volatile UINT8 *)((UINTN)bar+(n)))
#define R16(n) (*(volatile UINT16 *)((UINTN)bar+(n)))
#define R32(n) (*(volatile UINT32 *)((UINTN)bar+(n)))
#define OWN 0x80000000u
#define END 0x40000000u
#define SINGLE 0x30000000u
static int cache_supported(void){
    unsigned a=1,b,c,d;
    __asm__ volatile("cpuid":"+a"(a),"=b"(b),"=c"(c),"=d"(d));
    return (d&(1u<<19)) && ((b>>8)&255)*8==CACHE_LINE;
}
// Explicit payload maintenance remains for unverified platforms. Ownership
// barriers are required even when CPU and device share a coherent view.
static void sync_payload(UINT8 *p,unsigned bytes){
    if(dma_coherent)return;
    fence();
    for(unsigned j=0;j<bytes;j+=CACHE_LINE)
        __asm__ volatile("clflush (%0)"::"r"(p+j):"memory");
    fence();
    flush_lines+=(bytes+CACHE_LINE-1)/CACHE_LINE;
}
static void recycle(unsigned i){
    Desc *d=&ring->r[i];
    sync_payload(ring->in[i],RX_BYTES);
    d->buf=(UINTN)ring->in[i];d->aux=0;
    fence();
    d->flags=OWN|(i==NR-1?END:0)|RX_BYTES;
}
static void ring_init(void){
    rd=wr=rx_held=0;
    for(unsigned i=0;i<NR;i++){
        ring->in[i]=ring->slots[i]+256;
        recycle(i);
    }
    for(unsigned i=0;i<NT;i++){
        ring->out[i]=ring->slots[NR+i]+256;
        ring->t[i].flags=i==NT-1?END:0;
    }
    fence();
}
static UINT8 *tx_buffer(void){
    if(ring->t[wr].flags&OWN){tx_busy++;return NULL;}
    fence();
    return ring->out[wr];
}
// Only the foreground on core 0 can publish a TX descriptor.
static int send(UINTN n){
    Desc *d=&ring->t[wr];
    if(!n||n>1514||(d->flags&OWN))return 0;
    UINT8 *p=ring->out[wr];
    if(n<60){zero(p+n,60-n);n=60;}
    sync_payload(p,n);
    d->aux=0;d->buf=(UINTN)p;
    fence();d->flags=OWN|SINGLE|(wr==NT-1?END:0)|n;
    fence();R8(0x38)=0x40;wr=(wr+1)%NT;sent++;return 1;
}
static int send_reply(UINTN n){
    if(!rx_held||!n||n>1514)return 0;
    UINT8 *spare=tx_buffer();
    if(!spare)return 0;
    // ARP and echo replies reuse the received payload. RX gets the free
    // transmit buffer before its descriptor goes back to the controller.
    ring->out[wr]=ring->in[rd];ring->in[rd]=spare;
    swaps++;
    return send(n);
}
static void release_rx(void){
    if(!rx_held)return;
    recycle(rd);
    rd=(rd+1)%NR;rx_held=0;
}
// A successful receive borrows one buffer until release_rx(). The IRQ
// handler never advances the ring or hands a borrowed slot to the device.
static UINTN receive(UINT8 **packet){
    *packet=NULL;
    if(rx_held)return 0;
    UINT32 status=ring->r[rd].flags;
    if(status&OWN){
        UINT16 events=R16(0x3e);
        if(events && events!=0xffff){
            if(events&0x50)overflows++;
            R16(0x3e)=events&~0x20u;
        }
        return 0;
    }
    fence();
    frames++;rx_held=1;
    UINTN size=status&0x3fff;
    if((status&(SINGLE|0x00200000))!=SINGLE||size<18||size>1518){
        dropped++;release_rx();return 0;
    }
    size-=4;
    *packet=ring->in[rd];
    sync_payload(*packet,size);
    return size;
}
