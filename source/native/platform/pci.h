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
#endif
