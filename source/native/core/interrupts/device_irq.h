#include "pci_modes.h"
#include "target.h"
// Validate the actual MSI-X table length and the individual BAR span. An
// index is a device-local slot, independent of the target CPU's IDT vector.
static volatile UINT32 *device_msix_slot(const Device *d,unsigned index){
    if(!d||d->msix<0x40||d->msix>0xf4||(d->msix&3))return NULL;
    UINT32 cap=pci_read(d->key,d->msix);
    if((cap&255)!=17||index>((cap>>16)&0x7ff))return NULL;
    UINT32 t=pci_read(d->key,d->msix+4),bir=t&7;
    if(bir>=6)return NULL;
    UINT64 base=pci_base(d,bir),off=(UINT64)(t&~7u)+16*index;
    if(base<0x100000||base>=0x7fff00000000ULL||d->length[bir]<off+16||
       !cache_mmio(base+off,16))return NULL;
    return (volatile UINT32 *)(UINTN)(base+off);
}
static int device_msix_target(volatile UINT32 *entry,unsigned id,UINT16 vector){
    if(!entry||id>=255||vector<32||vector>=255)return 0;
    UINT32 address=0xfee00000u|(id<<12);
    entry[3]=1;
    if(!(entry[3]&1))return 0;
    entry[0]=address;entry[1]=0;entry[2]=vector;
    return entry[0]==address&&!entry[1]&&entry[2]==vector;
}
static int msix_unmask(volatile UINT32 *entry){
    if(!entry)return 0;
    entry[3]=0;
    return !(entry[3]&1);
}
// Queue owners publish the queue before unmasking this slot. Slot zero
// stays with the controller's admin vector on the boot CPU.
static volatile UINT32 *device_queue_vector(const Device *d,unsigned slot,unsigned core){
    if(!core||!slot||!d||!d->msix||pci_read(d->key,0)!=d->id||
       (pci_read(d->key,d->msix)>>30)!=2)return NULL;
    unsigned id=irq_target(core);
    if(id>=255)return NULL;
    volatile UINT32 *entry=device_msix_slot(d,slot);
    return device_msix_target(entry,id,VECTOR_QUEUE)?entry:NULL;
}
// Conventional MSI has different data offsets for 32- and 64-bit targets.
static int msi_unmask(UINT32 key,unsigned at,unsigned control){
    if(!(control&256))return 1;
    unsigned mask=at+((control&128)?16:12);
    pci_write32(key,mask,pci_read(key,mask)&~1u);
    return !(pci_read(key,mask)&1);
}
static int msi_install(UINT32 key,unsigned at,unsigned control,unsigned id,UINT16 vector){
    unsigned size=12+((control&128)?4:0)+((control&256)?8:0);
    if((control&1)||id>=255||vector<32||vector>=255||at<64||(at&3)||at>256-size)return 0;
    unsigned data=at+((control&128)?12:8);
    UINT32 address=0xfee00000u|(id<<12);
    pci_write32(key,at+4,address);
    if(control&128)pci_write32(key,at+8,0);
    pci_write16(key,data,vector);
    if(pci_read(key,at+4)!=address||((control&128)&&pci_read(key,at+8))||
       (pci_read(key,data)&65535)!=vector)return 0;
    pci_write16(key,at+2,(control&~0x70u)|1);
    if(((pci_read(key,at)>>16)&0x71)==1)return IRQ_MSI;
    pci_write16(key,at+2,control);
    return 0;
}
// Drivers that reset a device first also use this check before touching it.
static int device_irq_available(const Device *d){
    if(!d||pci_read(d->key,0)!=d->id)return 0;
    UINT32 key=d->key;
    unsigned x=d->msix,m=d->msi;
    return (!x||(x>=64&&x<=244&&!(x&3)&&(pci_read(key,x)&0x800000ff)==17))&&
           (!m||(m>=64&&m<=244&&!(m&3)&&(pci_read(key,m)&0x100ff)==5));
}
// Bind a driver's MSI-X slots to one service vector, or use one MSI.
// Zero slots explicitly requests conventional MSI. Never take a live route.
static int device_vectors(Device *d,UINT16 vector,unsigned slots){
    unsigned id=irq_target(0);
    if(id>=255||vector<32||vector>=255||slots>2048||!device_irq_available(d)||
       (pci_read(d->key,4)&6)!=6)return 0;
    UINT32 key=d->key;
    unsigned x=d->msix,m=d->msi;
    if(x&&slots&&device_msix_slot(d,slots-1)){
        unsigned c=pci_read(key,x)>>16;
        if(c&0x8000)return 0;
        pci_write16(key,x+2,c|0xc000);
        if((pci_read(key,x)>>30)==3){
            unsigned i=0;
            while(i<slots&&device_msix_target(device_msix_slot(d,i),id,vector))i++;
            if(i==slots){
                pci_write16(key,x+2,(c|0x8000)&~0x4000);
                if((pci_read(key,x)>>30)==2)return IRQ_MSIX;
            }
        }
        pci_write16(key,x+2,c);
        return 0;
    }
    return m?msi_install(key,m,pci_read(key,m)>>16,id,vector):0;
}
static int device_interrupts(Device *d,unsigned mode,unsigned slots,int enable){
    if(!d)return 0;
    unsigned x=mode==IRQ_MSIX,at=x?d->msix:d->msi;
    if(!at||(!x&&mode!=IRQ_MSI)||pci_read(d->key,0)!=d->id)return 0;
    UINT32 cap=pci_read(d->key,at),c=cap>>16;
    if((cap&255)!=(x?17:5))return 0;
    if(!enable){
        unsigned bit=x?0x8000:1;
        pci_write16(d->key,at+2,c&~bit);
        return !((pci_read(d->key,at)>>16)&bit);
    }
    if(!x)return (c&1)&&msi_unmask(d->key,at,c);
    if((c>>14)!=2||!slots||slots>(c&2047)+1)return 0;
    for(unsigned i=0;i<slots;i++)if(!msix_unmask(device_msix_slot(d,i)))return 0;
    return 1;
}
