typedef struct {volatile UINT32 flags;UINT32 aux;UINT64 buf;} Desc;
#define NR 256
#define RX_BYTES 1522
#define NT 8
typedef struct {
    Desc r[NR],t[NT];
    UINT8 reserved[8192-16*(NR+NT)];
    UINT8 in[NR][4096],out[NT][2048];
} Area;
_Static_assert(sizeof(Desc)==16 && sizeof(Area)%4096==0,"ring alignment");
static Area *ring;
static UINT32 bar;
static unsigned rd,wr,frames,dropped,overflows,sent;
#define R8(n) (*(volatile UINT8 *)((UINTN)bar+(n)))
#define R16(n) (*(volatile UINT16 *)((UINTN)bar+(n)))
#define R32(n) (*(volatile UINT32 *)((UINTN)bar+(n)))
#define OWN 0x80000000u
#define END 0x40000000u
#define SINGLE 0x30000000u
// Confine cache maintenance to the assigned, page-aligned RX arrays.
// No shared cache lines with the descriptor ring or unrelated memory.
static UINT8 *payload(unsigned i){return ring->in[i]+256;}
static int cache_supported(void){
    unsigned a=1,b,c,d;
    __asm__ volatile("cpuid":"+a"(a),"=b"(b),"=c"(c),"=d"(d));
    return (d&(1u<<19)) && ((b>>8)&255)==8;
}
static void sync_rx(unsigned i,unsigned bytes){
    fence();
    for(unsigned j=0;j<bytes;j+=64)
        __asm__ volatile("clflush (%0)"::"r"(payload(i)+j):"memory");
    fence();
}
static void recycle(unsigned i){
    Desc *d=&ring->r[i];
    sync_rx(i,RX_BYTES);
    UINT32 end=d->flags&END;
    fence();
    d->flags=OWN|end|RX_BYTES;
    fence();
}
static void refill(unsigned i){
    Desc *d=ring->r+i;
    UINT8 *p=payload(i);
    d->buf=(UINTN)p; d->aux=0;
    d->flags=(i==NR-1?END:0);
    recycle(i);
}
static int send(UINTN n){
    Desc *d=ring->t+wr;
    if(n>sizeof(tx)||!n||(d->flags&OWN))return 0;
    fence();
    cp(ring->out[wr],tx,n);
    if(n<60){zero(ring->out[wr]+n,60-n);n=60;}
    d->aux=0;d->buf=(UINTN)ring->out[wr];
    fence();d->flags=OWN|SINGLE|(wr==NT-1?END:0)|n;
    fence();R8(0x38)=0x40;wr=(wr+1)%NT;sent++;return 1;
}
static UINTN receive(void){
    UINT32 status=ring->r[rd].flags;
    if(status&OWN){
        // Service latched events even with interrupts masked. Only clear
        // the overflow latch after returning the completed descriptors.
        UINT16 events=R16(0x3e);
        if(events && events!=0xffff){
            if(events&0x50)overflows++;
            R16(0x3e)=events&~0x20u; // Link state belongs to network_loop.
        }
        return 0;
    }
    frames++;
    fence();UINTN size=status&0x3fff;
    if((status&(SINGLE|0x00200000))!=SINGLE||size<18||size>1518)size=0;
    if(size){
        size-=4;
        const volatile UINT8 *buffer=payload(rd);
        // Synchronize before inspecting the completed, page-aligned frame.
        // Poll in order, never consume an entry the chip still owns.
        UINT64 begin=ticks();
        while(ticks()-begin<hz/50000)__asm__ volatile("pause");
        sync_rx(rd,size);
        for(UINTN j=0;j<size;j++)rx[j]=buffer[j];
        if(!eq(rx,broadcast,6)&&!eq(rx,mac,6)){
            UINT64 until=ticks();
            while(ticks()-until<hz/5000)__asm__ volatile("pause");
            sync_rx(rd,size);
            for(UINTN j=0;j<size;j++)rx[j]=buffer[j];
        }
    }else dropped++;
    recycle(rd);rd=(rd+1)%NR;
    return size;
}
