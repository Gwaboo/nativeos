#include "path.h"
// Share the same controller and namespace rules across install and update.
static EFI_DEVICE_PATH *setup_controller(EFI_DEVICE_PATH *path,InstallTarget *t){
    EFI_HANDLE ctl=NULL;
    EFI_PCI_IO_PROTOCOL *pci=NULL;
    UINT32 id[3];UINTN seg;
    if(!path||EFI_ERROR(BS->LocateDevicePath(&PciIoProtocol,&path,&ctl))||
       EFI_ERROR(BS->HandleProtocol(ctl,&PciIoProtocol,(VOID**)&pci))||!pci||
       EFI_ERROR(pci->GetLocation(pci,&seg,&t->bus,&t->slot,&t->function))||seg||
       EFI_ERROR(pci->Pci.Read(pci,EfiPciIoWidthUint32,0,3,id))||
       path->Type!=MESSAGING_DEVICE_PATH)return NULL;
    if((id[2]>>8)==0x010802&&storage_namespace(path,&t->profile.ns)){
        t->unit=t->profile.ns;
    }else if((id[2]>>8)==0x010601&&path->SubType==0x12&&DevicePathNodeLength(path)==10&&
             ahci_direct((const UINT8*)path)){
        t->profile.ns=0;
        t->unit=u16le((UINT8*)path+4);
    }else return NULL;
    return NextDevicePathNode(path);
}
// Other firmware disks can hold the installed EFI image. Once firmware
// exits, use RAM until NativeOS has a driver for the boot controller.
static EFI_DEVICE_PATH *setup_target_path(EFI_DEVICE_PATH *path,InstallTarget *t,int removable){
    if(!path||DevicePathSize(path)>4096)return NULL;
    if(!removable){
        EFI_DEVICE_PATH *end=setup_controller(path,t);
        if(end)return end;
    }
    t->profile.ram=1;t->profile.ns=0;
    t->unit=~crc_feed(~0u,(UINT8*)path,DevicePathSize(path));
    for(;!IsDevicePathEnd(path);path=NextDevicePathNode(path)){
        if(path->Type==MEDIA_DEVICE_PATH)return path;
        if(path->Type==END_DEVICE_PATH_TYPE||DevicePathNodeLength(path)<4)return NULL;
    }
    return path;
}
static int setup_other_disk(EFI_HANDLE disk){
    EFI_DEVICE_PATH *a=DevicePathFromHandle(disk),*b=DevicePathFromHandle(setup_source);
    if(!a||!b)return 0;
    UINTN n=DevicePathSize(a);
    return n>4&&n<=4096&&DevicePathSize(b)>=4&&
        (DevicePathSize(b)<n||!eq((UINT8*)a,(UINT8*)b,n-4));
}
static void setup_identity(const InstallTarget *t){
    if(t->profile.ram){setup_note(L"UEFI %08x   RAM workspace",t->unit);return;}
    setup_note(L"%s %02x:%02x.%x   %s %d",t->profile.ns?L"NVMe":L"SATA",
        t->bus,t->slot,t->function,t->profile.ns?L"NS":L"port",t->unit);
}
// PI DiskInfo gives ATA IDENTIFY, but on NVMe it describes a namespace.
// For the NVMe model and serial request Identify Controller (CNS=1) via
// UEFI pass-through on the exact parent of the selected namespace.
typedef struct {
    EFI_GUID interface;
    VOID *inquiry;
    EFI_STATUS (EFIAPI *identify)(VOID *,VOID *,UINT32 *);
} SetupDiskInfo;
typedef struct {
    UINT64 timeout;VOID *data;UINT32 size;
    VOID *metadata;UINT32 metadata_size;UINT8 queue;
    UINT32 *command,*completion;
} SetupNvPacket;
typedef struct {
    UINT32 *mode;
    EFI_STATUS (EFIAPI *submit)(VOID *,UINT32,SetupNvPacket *,EFI_EVENT);
} SetupNvPass;
static int setup_nv_id(const InstallTarget *t,UINT8 *data){
    EFI_GUID protocol={0x52c78312,0x8edc,0x4233,{0x98,0xf2,0x1a,0x1a,0xa5,0xe3,0x88,0xa5}};
    EFI_DEVICE_PATH *node=DevicePathFromHandle(t->device);
    EFI_HANDLE ctl=NULL;
    UINT32 ns;
    SetupNvPass *pass=NULL;
    if(!node||EFI_ERROR(BS->LocateDevicePath(&protocol,&node,&ctl))||
       !storage_namespace(node,&ns)||ns!=t->profile.ns||
       EFI_ERROR(BS->HandleProtocol(ctl,&protocol,(VOID **)&pass))||!pass||!pass->submit||
       !pass->mode||pass->mode[1]>4096||(pass->mode[1]&&(UINTN)data%pass->mode[1]))return 0;
    // Opcode 06h, CDW10 valid, controller NSID zero, CDW10=1.
    UINT32 cmd[11]={6,4,0,0,0,1},completion[4]={0};
    SetupNvPacket p={.timeout=10000000,.data=data,.size=4096,.command=cmd,.completion=completion};
    return pass->submit(pass,0,&p,NULL)==EFI_SUCCESS&&p.size==4096&&!(completion[3]>>17);
}
static void setup_ascii(char *out,const UINT8 *src,unsigned n,unsigned swap){
    unsigned used=0;
    for(unsigned i=0;i<n;i++){
        UINT8 c=src[i^swap];
        if(!c||c<32||c>126)c=' ';
        if(used||c!=' ')out[used++]=(char)c;
    }
    while(used&&out[used-1]==' ')out[--used]=0;
}
static void setup_disk_name(const InstallTarget *t,UINT8 *data,char *model,char *serial){
    zero((UINT8 *)model,41);zero((UINT8 *)serial,21);zero(data,4096);
    if(t->profile.ram)return;
    if(t->profile.ns){
        if(!setup_nv_id(t,data))return;
        setup_ascii(model,data+24,40,0);setup_ascii(serial,data+4,20,0);
    }else{
        EFI_GUID protocol={0xd432a67f,0x14dc,0x484b,{0xb3,0xbb,0x3f,2,0x91,0x84,0x93,0x27}};
        EFI_GUID sata={0x9e498932,0x4abc,0x45af,{0xa3,0x4d,2,0x47,0x78,0x7b,0xe7,0xc6}};
        SetupDiskInfo *info=NULL;
        UINT32 bytes=512;
        if(EFI_ERROR(BS->HandleProtocol(t->device,&protocol,(VOID **)&info))||!info||
           !eq((UINT8 *)&info->interface,(UINT8 *)&sata,16)||!info->identify||
           info->identify(info,data,&bytes)!=EFI_SUCCESS||bytes!=512)return;
        setup_ascii(model,data+54,40,1);setup_ascii(serial,data+20,20,1);
    }
}
static void setup_profile(NativeProfile *m,const BootDisk *d,UINT32 ns,UINT32 serial,unsigned ram){
    *m=(NativeProfile){.magic={'N','A','T','I','V','E','0','1'},.first=d->first,.count=d->count,
                      .part=d->part,.ram=ram,.sector=d->bytes==512?0:d->bytes,.serial=serial,.ns=ns};
    cp(m->guid,d->guid,16);
    m->crc=~crc_feed(~0u,(const UINT8*)m,offsetof(NativeProfile,crc));
}
