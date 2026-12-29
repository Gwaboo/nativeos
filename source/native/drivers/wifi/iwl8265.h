// Intel 8265 PCIe, first generation flow handler.
// Probe enables register decode only. Initialization and passive scans are explicit.
#include "firmware.h"
#include "networks.h"
extern int firmware_sha256(const UINT8 *,UINTN,const UINT8 *);
extern int ws_idle(void);
extern int ws_open(const char*,unsigned,unsigned*);
extern int ws_close(unsigned);
extern int ws_stat(const char*,unsigned,unsigned*);
extern int ws_io(unsigned,int,uint64_t,uint8_t*,unsigned,unsigned*);
enum {
    IWL_FW_PAGES=(IWL_SIZE+4095)/4096, IWL_RX_LOG=8, IWL_RX_PAGES=1u<<IWL_RX_LOG,
    IWL_RX=1+IWL_TRANSFER/4096, IWL_KW=IWL_RX+IWL_RX_PAGES, IWL_TX=IWL_KW+1, IWL_QUEUES=31,
    IWL_TFD_PAGES=256*128/4096, IWL_BC=IWL_TX+IWL_QUEUES*IWL_TFD_PAGES,
    IWL_PAGE_BASE=IWL_BC+(IWL_QUEUES+3)/4, IWL_FRAMES=IWL_PAGE_BASE+41, IWL_DMA_PAGES=IWL_FRAMES+8
};
_Static_assert(IWL_RX_PAGES*4<=1024,"Status must follow the descriptor ring");
static struct {
    Device *dev;
    volatile UINT8 *regs;
    UINT8 *dma;
    unsigned rev,rf,blocked,irq,owned,verified,alive,loaded,events,last,csr,attempted;
    unsigned cpu1,cpu2,readptr,writeptr,control;
    unsigned scd,commands,replies,nvm,txant,rxant,channels[2],nvm_status,seq,section,bytes,pkt_len;
    unsigned offset,cal_count,cal_bytes,cal_types,cal_done;
    UINT8 *cal;
    unsigned cal_used,record[64],runtime,runtime_alive,runtime_ok,ack,init_events,init_bytes;
    const UINT8 *response;
    UINT64 permitted,scan_end,next,seen;
    unsigned stamp,quota_v2,dynamic_quota;
    unsigned want_scan,scanning,profile,scan_status,scan_channels,scan_frames,rx_channel;
    const char *status;
} wifi={.status="No supported radio"};
#define IW(off) (*(volatile UINT32 *)(wifi.regs+(off)))
static void wifi_probe(void){
    for(unsigned i=0;i<device_count;i++){
        Device *d=devices+i;
        if((d->class_rev>>8)!=0x028000||d->id!=0x24fd8086)continue;
        wifi.dev=d;
        wifi.regs=device_mapping(d,0,8192,1);
        if(!wifi.regs){wifi.status="Registers unavailable";return;}
        wifi.rev=IW(0x28);wifi.rf=IW(0x9c);
        if(wifi.rev==~0u||IW(0x24)==~0u){wifi.regs=NULL;wifi.status="Device asleep";return;}
        wifi.blocked=!(IW(0x24)&(1u<<27));
        wifi.status=wifi.blocked?"Radio blocked":"Controller detected";
        return;
    }
}
static int iwl_wait(unsigned reg,unsigned mask,unsigned value,unsigned ms){
    UINT64 start=ticks();
    do{
        unsigned v=IW(reg);
        if(v==~0u)return 0;
        if((v&mask)==value)return 1;
        __asm__ volatile("pause");
    }while(ticks()-start<(hz/1000)*ms);
    return 0;
}
static void wifi_quiesce(void){
    if(!wifi.owned)return;
    int idle=0;
    Device *d=wifi.dev;
    if(pci_read(d->key,0)==d->id){
        if(IW(0x20)!=~0u){
            IW(12)=0;
            IW(0x20)|=512;
            idle=iwl_wait(0x20,256,256,50);
        }
        pci_write16(d->key,4,pci_read(d->key,4)&~4u);
        if(pci_read(d->key,4)&4)idle=0;
        if(wifi.irq&&d->msi){
            unsigned c=pci_read(d->key,d->msi)>>16;
            if(c!=65535)pci_write16(d->key,d->msi+2,c&~1u);
            wifi.irq=0;
        }
        if(IW(0x20)!=~0u){IW(0x20)|=128;waitms(6);}
    }
    wifi.owned=wifi.scanning=0;wifi.response=NULL;
    // Never recycle pages after an unconfirmed DMA stop.
    if(idle&&wifi.dma){pages_put((UINTN)wifi.dma);wifi.dma=NULL;}
}
static UINT32 iwl_peripheral(unsigned reg){
    IW(0x448)=0x03000000|(reg&0xfffff);
    return IW(0x450);
}
static void iwl_write_peripheral(unsigned reg,unsigned value){
    IW(0x444)=0x03000000|(reg&0xfffff);
    IW(0x44c)=value;
}
static void iwl_queues(UINT32 base){
    // Keep all scheduler FIFOs inactive and give every queue an empty
    // 256-entry descriptor ring. The service channel is independent.
    iwl_write_peripheral(0xa02c10,0);
    IW(0x197c)=(base+IWL_KW*4096)>>4;
    for(unsigned q=0;q<IWL_QUEUES;q++){
        unsigned reg=q<16?0x19d0+4*q:q<20?0x1bf0+4*(q-16):0x1b20+4*(q-20);
        IW(reg)=(base+(IWL_TX+IWL_TFD_PAGES*q)*4096)>>8;
    }
    iwl_write_peripheral(0xa02da8,iwl_peripheral(0xa02da8)|0x40001);
}
static int iwl_claim(void){
    if(IW(0)==~0u)return 0;
    IW(0)|=0x400000;
    if(!iwl_wait(0,0x400000,0x400000,5))return 0;
    IW(0x88)|=32; // OS alive
    return 1;
}
static void iwl_settle(void){
    UINT64 ready=ticks()+hz/500000;
    while(ticks()<ready)__asm__ volatile("pause");
}
static int iwl_radio_on(void){
    wifi.control=IW(0x24);
    if(wifi.control==~0u){wifi.status="Controller inaccessible";return 0;}
    wifi.blocked=!(wifi.control&(1u<<27));
    if(wifi.blocked)wifi.status="Radio blocked";
    return !wifi.blocked;
}
static int iwl_ready(unsigned phy){
    if(wifi.owned||wifi.dma||!wifi.regs||!policy.root||!clock_ready)return 0;
    if(!iwl_radio_on())return 0;
    Device *d=wifi.dev;
    if(!d->msi||d->msix||(pci_read(d->key,d->msi)&0x10000)){
        wifi.status="MSI unavailable";return 0;
    }
    if(IW(12)){wifi.status="Controller busy";return 0;}
    wifi.attempted=1;
    if(!iwl_claim()){wifi.status="Ownership unavailable";return 0;}
    // Reset invalidates the original ownership handshake. The 8265
    // requires 5-6 ms before requesting ownership and starting its clocks.
    IW(0x20)|=128;waitms(6);
    if(!iwl_claim()){wifi.status="Post-reset ownership failed";return 0;}
    wifi.owned=1;
    IW(0x100)|=0x800000;IW(0x240)|=0xffff0000;IW(0)|=0x80000;
    IW(0x3c)|=2; // avoid L0s during transfers
    IW(0x24)|=4;iwl_settle();
    if(!iwl_wait(0x24,1,1,25)){wifi.status="Clock timeout";return 0;}
    if(!iwl_claim()){wifi.status="Firmware ownership failed";return 0;}
    IW(12)=0;IW(8)=~0u;IW(16)=~0u;
    if(!iwl_radio_on())return 0;
    IW(0x5c)=2;IW(0x5c)=4;
    IW(0x24)|=8;iwl_settle();
    if(!iwl_wait(0x24,17,1,20)){wifi.status="MAC access timeout";return 0;}
    // Radio type, stepping and dash are supplied by the image's PHY SKU.
    IW(0)=(IW(0)&~0xff0fu)|(wifi.rev&15)|((phy&3)<<10)|((phy&12)<<12)|((phy&48)<<8);
    IW(12)=0;IW(8)=~0u;IW(16)=~0u;
    wifi.dma=(void *)(UINTN)pages_get(IWL_DMA_PAGES,1);
    if(!wifi.dma||!cache_dma(wifi.dma,IWL_DMA_PAGES*4096)){wifi.status="No DMA32 pages";return 0;}
    zero(wifi.dma,IWL_DMA_PAGES*4096);
    UINT32 base=(UINTN)wifi.dma,*desc=(void*)wifi.dma;
    // The descriptor and staging pages precede the receive pages. Leave
    // eight entries unposted, including the required empty ring slot.
    for(unsigned i=0;i<IWL_RX_PAGES;i++)desc[i]=(base+IWL_RX*4096+4096*i)>>8;
    fence();
    IW(0x1c00)=0;IW(0x1c08)=0;IW(0x1c10)=0;IW(0x1bcc)=0;IW(0x1bc8)=0;
    IW(0x1bc4)=base>>8;IW(0x1bc0)=(base+1024)>>4;
    pci_write16(d->key,4,pci_read(d->key,4)|6);
    wifi.irq=device_vector(d,VECTOR_WIFI);
    if(!wifi.irq){wifi.status="MSI setup failed";return 0;}
    unmask_device_vector(d,wifi.irq);
    IW(0x1c00)=0x80001114|(IWL_RX_LOG<<20);
    wifi.regs[4]=0x40; // RX interrupt coalescing, byte access only
    IW(0x1bc8)=IWL_RX_PAGES-8;
    iwl_queues(base);
    IW(0xa8)|=0x800fffff; // 8265 shadow register support
    IW(8)=~0u;IW(16)=~0u;
    IW(12)=1u<<27; // service-channel completion only during the first image
    IW(0x5c)=2;IW(0x5c)=2;
    // Release the internal CPUs to the adapter's own secure boot ROM.
    iwl_write_peripheral(0xa030b4,0x01010101); // WFPM diagnostic sentinel
    iwl_write_peripheral(0x300c,1u<<24);
    return 1;
}
static int iwl_chunk(unsigned address,const UINT8 *src,unsigned n){
    cp(wifi.dma+4096,src,n);fence();
    IW(0x1e20)=0;
    IW(0x19c8)=address;
    IW(0x1948)=(UINTN)(wifi.dma+4096);IW(0x194c)=n;
    IW(0x1e28)=0x101003;IW(0x1e20)=0x80100000;
    UINT64 end=ticks()+hz/20;
    do{
        unsigned bits=IW(8);
        if(bits&0x22000000){wifi.csr=bits;return 0;}
        if(bits&0x08000000){
            IW(8)=0x08000000;IW(16)=3;
            (void)IW(8); // flush acknowledgements before reusing the stage
            wifi.loaded+=n;return 1;
        }
        clock_arm(hz/500);clock_wait(1);clock_arm(0);
    }while(ticks()<end);
    return 0;
}
// LMPM_CHICK is a peripheral register, addressed via the 8265 HBUS
// 20-bit address window with a four-byte transfer width.
static int iwl_transfer(unsigned addr,const UINT8 *src,unsigned n){
    if(addr<0x40000||addr>=0x58000)return iwl_chunk(addr,src,n);
    UINT32 bank=iwl_peripheral(0xa01ff8);
    if(bank==~0u||bank==0x5a5a5a5a)return 0;
    iwl_write_peripheral(0xa01ff8,bank|1);
    int ok=iwl_chunk(addr,src,n);
    iwl_write_peripheral(0xa01ff8,bank);
    return ok;
}
#include "commands.h"
static int iwl_boot(const IwlBundle *fw){
    if(!iwl_ready(fw->phy))return 0;
    const IwlImage *image=wifi.runtime?&fw->runtime:&fw->init;
    UINT64 deadline=ticks()+hz*2;
    for(unsigned cpu=0;cpu<2;cpu++){
        for(unsigned i=0;i<image->count[cpu];i++){
            const IwlSection *p=image->part[cpu]+i;
            for(unsigned sent=0;sent<p->length;){
                unsigned addr=p->address+sent;
                unsigned n=iwl_chunk_size(addr,p->length-sent);
                if(ticks()>deadline||!iwl_transfer(addr,p->bytes+sent,n)){wifi.status="Firmware DMA failed";return 0;}
                sent+=n;
            }
            IW(0x1af0)|=((2u<<i)-1)<<(cpu*16);
        }
        IW(12)=0xba00008b;
        IW(0x1af0)=cpu?~0u:0xffff;
    }
    if(!iwl_radio_on())return 0;
    // Hold the MAC request until we finish reading INIT notifications.
    deadline=ticks()+hz*2;
    volatile UINT16 *closed=(void *)(wifi.dma+1024);
    while(ticks()<deadline){
        unsigned bits=IW(8);wifi.csr|=bits;
        if(bits==~0u){wifi.status="Controller inaccessible";break;}
        if(bits&0x22000000){wifi.status="Firmware error";break;}
        if(bits){
            IW(8)=bits;
            if(bits&0x80000008)IW(16)=0x40030000;
            if(bits&0x08000000)IW(16)=3;
        }
        unsigned count=*closed&4095;
        fence();
        if(count>IWL_RX_PAGES-8){wifi.status="Invalid RX index";return 0;}
        while(wifi.events<count){
            const UINT8 *p=wifi.dma+IWL_RX*4096+4096*wifi.events++;
            unsigned len=iwl_le(p)&0x3fff;
            if(len<8||len>4092)continue;
            wifi.last=u16le(p+4);
            if(p[4]==1&&p[5]<=1&&u16le(p+8)==0xcafe){
                if(wifi.runtime){
                    wifi.runtime_alive=1;
                    wifi.status="Runtime ALIVE / bad scheduler";
                    if(len>=72&&iwl_scheduler(iwl_le(p+48)))iwl_runtime(fw);
                    return 1;
                }
                wifi.alive=1;wifi.status="INIT firmware responded";
                if(len>=72&&fw->dqa){
                    iwl_inventory(iwl_le(p+48));
                    if(wifi.replies==3)iwl_calibrate(fw);
                }
                return 1;
            }
        }
        clock_arm(hz/200);clock_wait(1);clock_arm(0);
    }
    wifi.control=IW(0x24);
    iwl_settle();
    if(iwl_wait(0x24,17,1,20)){
        wifi.cpu1=iwl_peripheral(0xa01e30);
        wifi.cpu2=iwl_peripheral(0xa01e34);
        wifi.readptr=IW(0x1bcc);wifi.writeptr=IW(0x1bc8);
    }
    if(!(wifi.csr&0x22000000))wifi.status=wifi.runtime?"No runtime response":"No INIT response";
    return 0;
}
// Read the original Intel image into ordinary RAM. Only a single checked
// chunk at a time is made available to the adapter through the service DMA.
static void wifi_load(int start){
    if(!wifi.dev||!wifi.regs||wifi.owned||wifi.dma)return;
    if(wifi.attempted){
        if(start!=2)return;
        Device *dev=wifi.dev;
        zero((UINT8 *)&wifi,sizeof wifi);
        wifi.status="Radio offline";wifi_probe();
        if(!wifi.regs||wifi.dev!=dev)return;
    }
    wifi.want_scan=start==2;
    static const UINT8 sha[32]={0x13,0x36,0xaf,0xcd,0x02,0x8e,0xd0,0x94,0xd1,0xfe,0x33,0x89,0x3c,0x84,0xc2,0x73,
        0xbb,0x57,0x11,0xbe,0x52,0x97,0x00,0x40,0x34,0x4a,0x75,0xa1,0x2f,0x27,0x6d,0x56};
    unsigned h,a[3],count=0;
    if(!ws_idle()){wifi.status="Storage busy";return;}
    wifi.verified=0;
    if(ws_open("/workspace/firmware/iwlwifi-8265-36.ucode",1,&h)){wifi.status="Firmware file missing";return;}
    UINT8 *b=(void *)(UINTN)pages_get(IWL_FW_PAGES,0);
    int ok=b&&!ws_stat(NULL,h,a)&&!a[2]&&a[0]==IWL_SIZE&&
        !ws_io(h,0,0,b,IWL_SIZE,&count)&&count==IWL_SIZE;
    if(ws_close(h))ok=0;
    IwlBundle fw;
    if(!ok||!firmware_sha256(b,count,sha)||!iwl_parse(&fw,b,count))wifi.status="Invalid firmware file";
    else{
        wifi.verified=1;wifi.status="Firmware verified";
        if(start&&!wifi.attempted){
            wifi.cal=(void *)(UINTN)pages_get(16,0);
            if(!wifi.cal)wifi.status="Calibration memory unavailable";
            else{
                iwl_boot(&fw);
                wifi_quiesce();
                if(wifi.cal_done&&wifi.cal_types==0x36&&!wifi.dma&&wifi.cal_count<=28){
                    wifi.runtime=1;
                    wifi.init_bytes=wifi.loaded;wifi.init_events=wifi.events;
                    wifi.offset=wifi.commands=wifi.events=wifi.csr=wifi.last=0;
                    wifi.status="Starting runtime";
                    iwl_boot(&fw);
                    if(!wifi.scanning)wifi_quiesce();
                }
                pages_put((UINTN)wifi.cal);wifi.cal=NULL;
            }
        }
    }
    if(b)pages_put((UINTN)b);
}
#include "station.h"
#include "scan.h"
#undef IW
