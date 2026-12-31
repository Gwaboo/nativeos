#include "path.h"
// Only offer a directly attached Windows boot manager.
static EFI_DEVICE_PATH *setup_controller(EFI_DEVICE_PATH *path){
    EFI_HANDLE ctl=NULL;
    EFI_PCI_IO_PROTOCOL *pci=NULL;
    UINT32 id[3],ns;UINTN seg,bus,slot,function;
    if(!path||EFI_ERROR(BS->LocateDevicePath(&PciIoProtocol,&path,&ctl))||
       EFI_ERROR(BS->HandleProtocol(ctl,&PciIoProtocol,(VOID**)&pci))||!pci||
       EFI_ERROR(pci->GetLocation(pci,&seg,&bus,&slot,&function))||seg||
       EFI_ERROR(pci->Pci.Read(pci,EfiPciIoWidthUint32,0,3,id))||
       path->Type!=MESSAGING_DEVICE_PATH)return NULL;
    int nvme=(id[2]>>8)==0x010802&&storage_namespace(path,&ns);
    int sata=(id[2]>>8)==0x010601&&path->SubType==0x12&&DevicePathNodeLength(path)==10&&
             ahci_direct((const UINT8*)path);
    return nvme||sata?NextDevicePathNode(path):NULL;
}
