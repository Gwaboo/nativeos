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
// Conventional MSI has different data offsets for 32- and 64-bit targets.
static void msi_unmask(UINT32 key,unsigned at,unsigned control){
    unsigned mask=at+((control&128)?16:12);
    if(control&256)pci_write32(key,mask,pci_read(key,mask)&~1u);
}
static int msi_install(UINT32 key,unsigned at,unsigned control,unsigned id,UINT16 vector,int unmask){
    if(control&1)return 0;
    unsigned data=at+((control&128)?12:8);
    UINT32 address=0xfee00000u|(id<<12);
    pci_write32(key,at+4,address);
    if(control&128)pci_write32(key,at+8,0);
    pci_write16(key,data,vector);
    if(unmask)msi_unmask(key,at,control);
    if(pci_read(key,at+4)!=address||(pci_read(key,data)&65535)!=vector)return 0;
    pci_write16(key,at+2,(control&~0x70u)|1);
    return (pci_read(key,at)>>16)&1;
}
// Install a single MSI or MSI-X entry zero while the device is quiescent.
// The caller enables interrupts at the source after its rings are ready.
static int device_vector(Device *d,UINT16 vector){
    unsigned id=cpu_leaf(1,0).b>>24;
    if(!d||id>=255||(pci_read(d->key,4)&6)!=6)return 0;
    UINT32 key=d->key;
    unsigned x=d->msix,m=d->msi;
    if((x&&(pci_read(key,x)>>31))||(m&&(pci_read(key,m)&0x10000)))return 0;
    if(x&&x<=0xf4){
        UINT32 c=pci_read(key,x)>>16;
        volatile UINT32 *entry=device_msix_slot(d,0);
        if(entry){
            pci_write16(key,x+2,c|0xc000);
            if((pci_read(key,x)>>30)!=3){pci_write16(key,x+2,c);return 0;}
            if(!device_msix_target(entry,id,vector)){pci_write16(key,x+2,c);return 0;}
            // Keep the entry masked until the IDT and timer are ready.
            pci_write16(key,x+2,(c|0x8000)&~0x4000);
            return (pci_read(key,x)>>30)==2?2:0;
        }
    }
    if(!m||m>0xe8)return 0;
    return msi_install(key,m,pci_read(key,m)>>16,id,vector,0);
}
static void unmask_device_vector(Device *d,unsigned mode){
    if(mode==2){
        volatile UINT32 *entry=device_msix_slot(d,0);
        if(entry){entry[3]=0;(void)entry[3];}
    }else msi_unmask(d->key,d->msi,pci_read(d->key,d->msi)>>16);
}
