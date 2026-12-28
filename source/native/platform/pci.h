// PCI segment 0. Cache firmware-assigned BAR lengths before handoff.
// Enumerate functions again using configuration mechanism 1 after handoff.
#ifndef LAB_PCI_H
#define LAB_PCI_H
enum {MAX_DEVICES=128};
typedef struct {UINT32 key,id,class_rev,sub,bar[6];UINT64 length[6];UINT8 msi,msix,assigned;} Device;
static Device devices[MAX_DEVICES];
static unsigned device_count,firmware_count;
static UINT32 pci_read(UINT32 key,unsigned off){
    UINT32 data=key|(off&252);
    __asm__ volatile("outl %0,%w1"::"a"(data),"d"(0xcf8):"memory");
    __asm__ volatile("inl %w1,%0":"=a"(data):"d"(0xcfc):"memory");
    return data;
}
static void pci_write16(UINT32 key,unsigned off,UINT16 val){
    pci_read(key,off);
    __asm__ volatile("outw %w0,%w1"::"a"(val),"d"(0xcfc+(off&2)):"memory");
}
static inline void pci_write32(UINT32 key,unsigned off,UINT32 val){
    pci_read(key,off);
    __asm__ volatile("outl %0,%w1"::"a"(val),"d"(0xcfc):"memory");
}
static Device *pci_device(UINT32 key){
    for(unsigned i=0;i<device_count;i++)if(devices[i].key==key)return &devices[i];
    return NULL;
}
static Device *pci_class(UINT32 type){
    for(unsigned i=0;i<device_count;i++)if((devices[i].class_rev>>8)==type)return &devices[i];
    return NULL;
}
static UINT64 pci_base(const Device *dev,unsigned i){
    if(!dev||i>5||!dev->bar[i]||(dev->bar[i]&1))return 0;
    UINT64 a=dev->bar[i]&~15u;
    if((dev->bar[i]&6)==4&&i<5)a|=(UINT64)dev->bar[i+1]<<32;
    return a;
}
static int pci_firmware(EFI_PCI_IO_PROTOCOL *io,UINTN seg,UINTN bus,UINTN slot,UINTN func,UINT32 *cfg){
    if(seg||device_count>=MAX_DEVICES||bus>255||slot>31||func>7)return 1;
    Device *d=&devices[device_count++];
    d->key=0x80000000u|(bus<<16)|(slot<<11)|(func<<8);d->id=cfg[0];
    if(((cfg[3]>>16)&127)||!io->GetBarAttributes)return 1;
    d->assigned=1;
    for(unsigned i=0;i<6;i++)d->bar[i]=cfg[4+i];
    for(unsigned i=0;i<6;i++){
        VOID *resources=NULL;
        if(d->bar[i]&&!EFI_ERROR(io->GetBarAttributes(io,i,NULL,&resources))&&resources){
            UINT8 *r=resources;
            if(r[0]==0x8a&&u16le(r+1)==43&&r[3]==0&&u64le(r+14)==pci_base(d,i))
                d->length[i]=u64le(r+38);
            FreePool(resources);
        }
        if((d->bar[i]&7)==4)i++;
    }
    return 1;
}
static void pci_discover(void){
    UINT8 buses[256]={1};firmware_count=device_count;
    for(unsigned i=0;i<firmware_count;i++)buses[(devices[i].key>>16)&255]=1;
    for(unsigned b=0;b<256;b++)if(buses[b])for(unsigned s=0;s<32;s++){
        unsigned count=1;
        for(unsigned f=0;f<count;f++){
            UINT32 key=0x80000000u|(b<<16)|(s<<11)|(f<<8),id=pci_read(key,0);
            if(!(id&65535)||(id&65535)==65535)continue;
            UINT32 hdr=(pci_read(key,12)>>16)&255;
            if(!f&&(hdr&128))count=8;
            Device *d=pci_device(key);
            if(!d){
                if(device_count==MAX_DEVICES)continue;
                d=&devices[device_count++];d->key=key;
            }
            if(d->id!=id)d->assigned=0;
            if(d->id!=id)zero((UINT8*)d->length,sizeof d->length);
            d->id=id;d->class_rev=pci_read(key,8);
            if((hdr&127)==1)buses[(pci_read(key,24)>>8)&255]=1;
            if(!(hdr&127)){
                d->sub=pci_read(key,0x2c);
                for(unsigned j=0;j<6;j++){
                    UINT32 raw=pci_read(key,16+j*4);
                    if(raw!=d->bar[j])d->assigned=0;
                    if(raw!=d->bar[j])zero((UINT8*)d->length,sizeof d->length);
                    d->bar[j]=raw;
                }
            }
            if(pci_read(key,4)&0x100000){
                unsigned off=pci_read(key,0x34)&255;
                for(unsigned i=0;i<48&&off>=64&&off<=252&&!(off&3);i++){
                    UINT32 c=pci_read(key,off);
                    if((c&255)==5)d->msi=off;
                    if((c&255)==17)d->msix=off;
                    off=(c>>8)&255;
                }
            }
        }
    }
}
static Device *pci_network(void){
    Device *best=NULL;
    for(unsigned i=0;i<device_count;i++){
        Device *d=&devices[i];
        UINT64 a=pci_base(d,2);
        if(!rtl_candidate(d->id,d->class_rev)||a<0x100000||
           a>=0xfffff000||(a&4095)||!d->assigned||(d->length[2]&&d->length[2]<256)||
           !cache_mmio(a,256)||!cache_dma(ring,sizeof(*ring)))continue;
        // Firmware may leave memory decode off during the handoff. Only
        // inspect XID with decode on. startnic repeats this before reset.
        UINT16 cmd=pci_read(d->key,4);
        if(!(cmd&2))pci_write16(d->key,4,cmd|2);
        int ok=(pci_read(d->key,4)&2)&&(((*(volatile UINT32 *)(UINTN)(a+0x40)>>20)&0x7cf)==RTL_XID);
        if(!(cmd&2))pci_write16(d->key,4,cmd);
        if(!ok)continue;
        if(!best||d->key<best->key)best=d;
    }
    return best;
}
#endif
