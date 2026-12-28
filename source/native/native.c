// OptiPlex 3050 x64. Only the boot processor. No services after exit.
#include <efi.h>
#include <efilib.h>
#include "glyphs.h"
#include "wire.h"
#include "metrics.h"
static UINT64 ticks(void){
    UINT32 lo,hi;__asm__ volatile("rdtsc":"=a"(lo),"=d"(hi));
    return ((UINT64)hi<<32)|lo;
}
static UINT64 hz;
static void waitms(UINTN ms){
    UINT64 t=ticks();while(ticks()-t<hz*ms/1000)__asm__ volatile("pause");
}
static volatile UINT32 *fb;
static UINTN sw,sh,stride,scale;
static void line(int row,const char *s){
    UINTN x0=(sw-48*12*scale)/2,y0=(sh-9*24*scale)/2+row*24*scale;
    for(UINTN x=0;x<48;x++){
        unsigned c=*s?(unsigned char)*s++:32;
        if(c<32||c>126)c=32;
        for(UINTN j=0;j<24*scale;j++){
            volatile UINT32 *d=fb+(y0+j)*stride+x0+x*12*scale;
            UINT32 bits=glyph[c-32][j/scale];
            for(UINTN i=0;i<12*scale;i++)
                d[i]=(bits&(1u<<(i/scale)))?(row==0?0x80bfff:0xe0e7f0):0x07101b;
        }
    }
}
static void showip(void){
    char s[48]="DHCP ACK    ";int p=12;
    for(int i=3;i>=0;i--){
        int b=(addr>>(8*i))&255;
        if(b>=100)s[p++]='0'+b/100;
        if(b>=10)s[p++]='0'+b/10%10;
        s[p++]='0'+b%10;if(i)s[p++]='.';
    }
    s[p]=0;line(4,s);
}
static void stop(const char *why) __attribute__((noreturn));
static void stop(const char *why){line(6,why);for(;;)__asm__ volatile("cli; hlt");}

// Realtek 10ec:8168 rev 15 on the Dell's bus 02:00.0, BAR2 only.
static UINT32 config(UINT8 off){
    UINT32 v=0x80020000u|off;
    __asm__ volatile("outl %0,%w1"::"a"(v),"d"(0xcf8):"memory");
    __asm__ volatile("inl %w1,%0":"=a"(v):"d"(0xcfc):"memory");
    return v;
}
static void command(UINT16 val){
    config(4);
    __asm__ volatile("outw %w0,%w1"::"a"(val),"d"(0xcfc):"memory");
}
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
static unsigned rd,wr,frames,dropped,overflows,offers,acks,rejected,sent;
static void digits(char *p,unsigned n){
    for(int i=4;i>=0;i--){p[i]='0'+n%10;n/=10;}
}
static void counters(void){
    char a[]="TX 00000  RX 00000  Bad 00000  Overrun 00000";
    char b[]="Offers 00000  ACKs 00000  Rejected 00000";
    digits(a+3,sent);digits(a+13,frames);digits(a+24,dropped);digits(a+39,overflows);
    digits(b+7,offers);digits(b+19,acks);digits(b+35,rejected);
    line(2,a);line(5,b);
}
#define R8(n) (*(volatile UINT8 *)((UINTN)bar+(n)))
#define R16(n) (*(volatile UINT16 *)((UINTN)bar+(n)))
#define R32(n) (*(volatile UINT32 *)((UINTN)bar+(n)))
#define OWN 0x80000000u
#define END 0x40000000u
#define SINGLE 0x30000000u
static void fence(void){__asm__ volatile("mfence":::"memory");}
// Confine cache maintenance to the assigned, page-aligned RX arrays.
// No shared cache lines with the descriptor ring or unrelated memory.
static UINT8 *payload(unsigned i){return ring->in[i]+256;}
static unsigned untouched,addr_changed,icmp_in,icmp_out;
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
    UINT8 *p=payload(i);
    for(unsigned j=0;j<16;j++)p[j]=0xa5;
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
static UINT32 bad_end,method,initial_oob,fifo_stage,queues_before,queues_after;
static UINT32 zeros,unmatched,shortdhcp,delayed,hwDest,frame342,hw342;
static UINTN receive(void){
    UINT32 status=ring->r[rd].flags;
    if(status&OWN){
        // Service latched events even with interrupts masked. Only clear
        // the overflow latch after returning the completed descriptors.
        UINT16 events=R16(0x3e);
        if(events && events!=0xffff){
            if(events&0x50)overflows++;
            R16(0x3e)=events;
        }
        return 0;
    }
    frames++;
    fence();UINTN size=status&0x3fff;
    if((status&(SINGLE|0x00200000))!=SINGLE||size<18||size>1518)size=0;
    if(size){
        if(status&0x06000000u)hwDest++;
        if(size==346)hw342++;
        size-=4;
        if(ring->r[rd].buf!=(UINTN)payload(rd))addr_changed++;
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
            if(rx[0]!=buffer[0] || rx[5]!=buffer[5])delayed++;
            for(UINTN j=0;j<size;j++)rx[j]=buffer[j];
        }
        if(!eq(rx,broadcast,6)&&!eq(rx,mac,6))unmatched++;
        if(get32(rx)==0xa5a5a5a5 && be16(rx+4)==0xa5a5)untouched++;
        if(!get32(rx)&&!be16(rx+4))zeros++;
        if(size==342&&be16(rx+12)==0x800)frame342++;
        if(size>=42 && size<342 && be16(rx+12)==0x800 && be16(rx+34)==67)shortdhcp++;
    }else dropped++;
    if((status&END)!=(rd==NR-1?END:0))bad_end++;
    recycle(rd);rd=(rd+1)%NR;
    return size;
}
// Extended MAC registers on the RTL8168H. No NVM or PHY writes.
static unsigned chip,profile,bcasts,ucasts,ipv4count,dhcpreplies;
static int eri_ready(int reading){
    for(int i=0;i<100;i++){
        if((R32(0x74)>>31)==(UINT32)reading)return 1;
        UINT64 t=ticks();while(ticks()-t<hz/10000)__asm__ volatile("pause");
    }
    return 0;
}
static int eri_set(UINT32 at,UINT32 mask,UINT32 value){
    R32(0x70)=value;
    R32(0x74)=0x80000000u|(mask<<12)|at;
    return eri_ready(0);
}
static int setup_filter(void){
    if(chip!=0x541)return 0;
    R32(0x74)=0xf0dc;
    if(!eri_ready(1))return 0;
    UINT32 filter=R32(0x70);
    if(filter==0xffffffff)return 0;
    // 8168H FIFO allocations and flow-control thresholds, then restart its packet filter.
    if(!eri_set(0xc8,15,(8u<<16)|2)||!eri_set(0xe8,15,(16u<<16)|6)||
       !eri_set(0xcc,3,0x38)||!eri_set(0xd0,3,0x48))return 0;
    if(!eri_set(0xdc,1,filter&0xfe))return 0;
    return eri_set(0xdc,1,(filter&255)|0x1d);
}
// Temporary, one-way Ethernet diagnostic to the X570 only. First 120 s,
// up to one per second. No received traffic is copied into these frames.
static UINT16 aggregate_before,aggregate_after;
static UINT64 start_diag,last_diag;
static void report(unsigned state){
    static const UINT8 workstation[6]={0xf4,0xe9,0xd4,0xc1,0xf8,0xe0};
    UINT64 now=ticks();
    if(now-start_diag>120*hz || (last_diag && now-last_diag<hz))return;
    last_diag=now;
    zero(tx,108);cp(tx,workstation,6);cp(tx+6,mac,6);put16(tx+12,0x88b5);
    cp(tx+14,(const UINT8 *)"DL07",4);
    UINT16 fields[]={(UINT16)((now-start_diag)/hz),state,direct,chip,profile,
        frames,dropped,overflows,bcasts,ucasts,ipv4count,dhcpreplies,
        offers,acks,rejected,sent,zeros,unmatched,shortdhcp,delayed,hwDest,frame342,hw342,untouched,addr_changed,icmp_in,icmp_out,aggregate_before&15,aggregate_after&15,
        method,initial_oob,fifo_stage,queues_before,queues_after,bad_end,
        perf.frames,perf.fps10,perf.render100,perf.copy100,perf.worst100,perf.late,
        perf.w,perf.h,perf.video,rd};
    for(UINTN i=0;i<sizeof(fields)/2;i++)put16(tx+18+2*i,fields[i]);
    send(108);
}
static void observe(UINTN n){
    if(n<14)return;
    if(eq(rx,broadcast,6))bcasts++;
    if(eq(rx,mac,6))ucasts++;
    if(be16(rx+12)!=0x0800)return;
    ipv4count++;
    if(n>=42 && rx[23]==1 && rx[34]==8)icmp_in++;
    if(n>=42 && rx[23]==17 && be16(rx+34)==67 && be16(rx+36)==68)dhcpreplies++;
}
#include "link.h"
// This stack expects one data buffer per completed descriptor.
// Match the RTL8168H MAC initialization in r8168 and Linux r8169.
// Only the XID 541 receive aggregation control and counters are touched.
static UINT16 mac_read(UINT32 word){
    R32(0xb0)=word<<15;
    return (UINT16)R32(0xb0);
}
static void mac_write(UINT32 word,UINT16 value){
    R32(0xb0)=0x80000000u|(word<<15)|value;
    (void)R32(0xb0);
}
static void one_frame_mode(void){
    if(chip!=0x541)stop("Unexpected RTL8168 revision");
    UINT16 initial=mac_read(0xe63e);
    if(initial==0xffff)stop("Cannot read RTL8168H RX mode");
    aggregate_before=initial;
    UINT16 normal=initial&0xfff0u;
    mac_write(0xe63e,normal);
    mac_write(0xe63e,normal|1);
    mac_write(0xe63e,normal);
    mac_write(0xc094,0);
    mac_write(0xc09e,0);
    aggregate_after=mac_read(0xe63e);
}
#include "rtl8168h.h"
static void startnic(void){
    if(!cache_supported())stop("Unsupported CPU cache line");
    if(!bar)stop("No matching Dell RTL8168 PCI resource");
    if(config(0)!=0x816810ec||config(0x2c)!=0x07a31028||
       (config(8)&255)!=0x15||(config(0x18)&~15u)!=bar||
       ((config(0x18)&4)&&config(0x1c)))stop("PCI identity or BAR changed at exit");
    UINT16 cmd=config(4);
    cmd=(cmd|0x402)&~4u;
    command(cmd);
    if((config(4)&6)!=2)stop("PCI memory decode unavailable");
    for(int i=0;i<6;i++)if(R8(i)!=mac[i])stop("Wired MAC mismatch or NIC unavailable");
    chip=(R32(0x40)>>20)&0x7cf;
    if(chip!=0x541)stop("Unexpected RTL8168 chip");
    UINT16 variant=mac_read(0xd006)>>8;
    method=variant==1?35:variant==3?36:30;
    shared_fifo();
    one_frame_mode();
    R8(0x6f)|=0xc0;
    line(3,"RTL8168     Negotiating link");
    profile=relink();
    for(int i=0;i<100&&!(R8(0x6c)&2);i++)waitms(50);
    soft_reset();
    for(unsigned i=0;i<NR;i++)refill(i);
    ring->t[NT-1].flags=END;
    fence();
    queue_setup();
    command(cmd|4);
    if(!(config(4)&4))stop("PCI bus master unavailable");
    R8(0x37)=12;
    R16(0x3e)=0xffff;
    if((R8(0x37)&12)!=12)stop("Realtek TX / RX disabled");
}
#include "storage.h"
#include "console.h"
#include "reset.h"
#include "bootvars.h"
#include "telemetry.h"
static void run(void) __attribute__((noreturn));
static void run(void){
    for(UINTN y=0;y<sh;y++)for(UINTN x=0;x<sw;x++)fb[y*stride+x]=0x07101b;
    line(0,"OPTIPLEX 3050    /    BARE METAL     13.1");
    line(1,"UEFI boot services ended     Boot CPU only");
    line(8,"Power cycle  /  F12 for Windows NVMe");
    line(3,"RTL8168     Checking adapter");
    line(7,"NVMe   Checking boot volume");
    storage_start();
    line(7,storage_label());
    startnic();

    start_diag=ticks();
    unsigned cycle=0;
    for(;;){
        line(3,"RTL8168     Waiting for cable link");
        while(!(R8(0x6c)&2)||R8(0x6c)==255)waitms(100);
        line(3,(R8(0x6c)&16)?"RTL8168     Link up     1000 Mbps":"RTL8168     Link up");
        direct=(cycle++%2)==0;
        // First try INIT-REBOOT for this Dell's last assigned address.
        // Never use it without a matching DHCPACK.
        if(cycle==1){
            xid=(UINT32)ticks();addr=0xc0a801df;server=lease=0;
            line(4,"DHCP        Confirming previous lease");
            for(int i=0;i<2 && !lease;i++){
                send(request(2));
                UINT64 start=ticks();
                while(ticks()-start<hz*(2u<<i)){
                    UINTN n=receive();
                    observe(n);
                    if(n && dhcp(n,2)){acks++;break;}
                    report(4);
                    if(!n)waitms(1);
                }
            }
            if(lease)goto online;
        }
        xid=(UINT32)ticks();addr=server=lease=0;
        for(int stage=0;stage<2;stage++){
            int ok=0;
            line(4,stage?"DHCP        Offer received, requesting":(direct?"DHCP        Waiting for direct offer":"DHCP        Waiting for broadcast offer"));
            for(int i=0;i<3&&!ok;i++){
                counters();
                if(!send(request(stage))){line(6,"TX queue is full");break;}
                UINT64 t=ticks(),refresh=t;
                while(ticks()-t<hz*(2u<<i)){
                    UINTN n=receive();
                    observe(n);
                    if(n&&dhcp(n,stage)){
                        if(stage)acks++;else offers++;
                        ok=1;break;
                    }
                    if(n>=282 && be16(rx+12)==0x0800 && rx[23]==17 &&
                       be16(rx+34)==67 && be16(rx+36)==68 &&
                       get32(rx+46)==xid && eq(rx+70,mac,6))rejected++;
                    if(!n)__asm__ volatile("pause");
                    if(ticks()-refresh>=hz){report(stage+1);counters();refresh=ticks();}
                }
            }
            if(!ok)break;
        }
        if(!lease){
            const char *msg=addr?"No ACK accepted. Retrying":"No offer accepted. Retrying";
            line(6,ring->t[(wr+NT-1)%NT].flags&OWN?"TX stalled. Retrying":msg);
            counters();
            UINT64 delay=ticks();
            while(ticks()-delay<hz*3){
                UINTN n=receive();
                observe(n);
                if(n&&addr&&dhcp(n,1)){acks++;break;}
                if(!n)waitms(1);
            }
            line(6,"");
            if(!lease)continue;
        }
online:
        online_loop();
    }
}
// Discover assigned hardware without starting any firmware network stack.
static void findnic(void){
    EFI_HANDLE *all=NULL;UINTN n=0;
    if(EFI_ERROR(BS->LocateHandleBuffer(ByProtocol,&PciIoProtocol,NULL,&n,&all)))return;
    for(UINTN i=0;i<n;i++){
        EFI_PCI_IO_PROTOCOL *p;
        UINTN seg,b,d,f; UINT32 cfg[12];
        if(EFI_ERROR(BS->HandleProtocol(all[i],&PciIoProtocol,(VOID**)&p))||
           EFI_ERROR(p->GetLocation(p,&seg,&b,&d,&f))||seg||b!=2||d||f||
           EFI_ERROR(p->Pci.Read(p,EfiPciIoWidthUint32,0,12,cfg))||
           cfg[0]!=0x816810ec||cfg[11]!=0x07a31028||cfg[2]!=0x02000015||
           (cfg[6]&3)||((cfg[6]&4)&&cfg[7]))continue;
        UINT32 a=cfg[6]&~15u;
        if(a>=0x100000 && a<0xfffff000 && !(a&0xfff))bar=a;
    }
    FreePool(all);
}
EFI_STATUS efi_main(EFI_HANDLE image,EFI_SYSTEM_TABLE *sys){
    InitializeLib(image,sys);
    reset_prepare(sys);
    EFI_LOADED_IMAGE *loaded=NULL;
    if(!EFI_ERROR(BS->HandleProtocol(image,&LoadedImageProtocol,(VOID**)&loaded))&&loaded&&
       loaded->LoadOptionsSize==sizeof(perf)&&loaded->LoadOptions){
        MenuMetrics candidate;
        CopyMem(&candidate,loaded->LoadOptions,sizeof(candidate));
        if(candidate.magic==LAB_FPS_MAGIC)perf=candidate;
    }
    EFI_GRAPHICS_OUTPUT_PROTOCOL *g=NULL;
    if(EFI_ERROR(BS->HandleProtocol(ST->ConsoleOutHandle,&GraphicsOutputProtocol,(VOID**)&g))&&
       EFI_ERROR(BS->LocateProtocol(&GraphicsOutputProtocol,NULL,(VOID**)&g)))return EFI_UNSUPPORTED;
    if(!g||!g->Mode||!g->Mode->Info||!g->Mode->FrameBufferBase)return EFI_UNSUPPORTED;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *p=g->Mode->Info;
    sw=p->HorizontalResolution;sh=p->VerticalResolution;stride=p->PixelsPerScanLine;
    if(p->PixelFormat>PixelBlueGreenRedReserved8BitPerColor||sw<640||sh<360||
       stride<sw||g->Mode->FrameBufferSize/4/stride<sh)return EFI_UNSUPPORTED;
    scale=sw>=1280&&sh>=640?2:1;
    fb=(volatile UINT32 *)(UINTN)g->Mode->FrameBufferBase;
    provisioned=read_keys(loaded);
    EFI_PHYSICAL_ADDRESS stack=0;
    if(provisioned && !EFI_ERROR(BS->AllocatePages(AllocateAnyPages,EfiLoaderData,2048,&stack)))
        stack_top=(void *)(UINTN)(stack+2048*4096);
    storage_prepare(loaded);
    findnic();
    UINT64 t=ticks();if(EFI_ERROR(BS->Stall(50000)))return EFI_DEVICE_ERROR;
    hz=(ticks()-t)*20;
    if(hz<1000000||hz>20000000000ULL)return EFI_DEVICE_ERROR;
    EFI_PHYSICAL_ADDRESS base=0xffffffffULL;
    EFI_STATUS s=BS->AllocatePages(AllocateMaxAddress,EfiLoaderData,sizeof(Area)/4096,&base);
    if(EFI_ERROR(s))return s;
    ring=(Area *)(UINTN)base;
    zero((UINT8 *)ring,sizeof(Area));
    EFI_MEMORY_DESCRIPTOR *map=NULL;
    UINTN bytes=0,k=0,ds=0;UINT32 ver=0;
    Print(L"Bare Metal 13.1 - handing off\r\n");
    if(BS->GetMemoryMap(&bytes,NULL,&k,&ds,&ver)!=EFI_BUFFER_TOO_SMALL)goto fail;
    UINTN cap=bytes+65536;
    if(EFI_ERROR(BS->AllocatePool(EfiLoaderData,cap,(VOID**)&map)))goto fail;
    for(int i=0;i<3;i++){
        bytes=cap;
        s=BS->GetMemoryMap(&bytes,map,&k,&ds,&ver);
        if(EFI_ERROR(s))break;
        s=BS->ExitBootServices(image,k);
        if(s==EFI_INVALID_PARAMETER)continue;
        if(EFI_ERROR(s))break;
        __asm__ volatile("cli":::"memory");
        run();
    }
    stop("ExitBootServices failed. Power cycle.");
fail:
    BS->FreePages(base,sizeof(Area)/4096);
    return EFI_OUT_OF_RESOURCES;
}
