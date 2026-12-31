// PCI segment 0. Cache firmware-assigned BAR lengths before handoff.
// Enumerate functions again using configuration mechanism 1 after handoff.
#ifndef LAB_PCI_H
#define LAB_PCI_H
#include "pci_scan.h"
static int pci_firmware(EFI_PCI_IO_PROTOCOL *io,UINTN seg,UINTN bus,UINTN slot,UINTN func,UINT32 *cfg){
    if(seg||bus>255||slot>31||func>7)return 1;
    if(device_count>=MAX_DEVICES){hardware.pci_incomplete=1;return 1;}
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
static Device *pci_network(void){
    Device *best=NULL;
    for(unsigned i=0;i<device_count;i++){
        Device *d=&devices[i];
        UINT64 a=pci_base(d,2);
        if(!rtl_candidate(d->id,d->class_rev)||a<0x100000||
           a>=0xfffff000||(a&4095)||!d->assigned||(d->length[2]&&d->length[2]<256)||
           !cache_mmio(a,256)||!dma_region(ring,sizeof(*ring),0))continue;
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
