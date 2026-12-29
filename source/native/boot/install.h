// Portable builds only. This chooser runs before ExitBootServices. The
// default path never enumerates installation targets or opens a write handle.
#define MEDIA_FLAG L"\\EFI\\NativeOS\\Live.txt"
#define BOOT_FILE L"\\EFI\\BOOT\\BOOTX64.EFI"
#define PROFILE_FILE L"\\EFI\\NativeOS\\Volume.bin"
#define MEDIA_CATALOG L"\\EFI\\NativeOS\\Native.cat"
typedef struct {
    EFI_HANDLE device;
    NativeProfile profile;
    UINTN bus,slot,function;
    UINT32 media;
} InstallTarget;
static EFI_BLOCK_IO *setup_disk;
static UINT32 setup_media;
static UINT8 setup_buffer[4096] __attribute__((aligned(4096)));
static const uint8_t *setup_sector(uint64_t lba){
    if(!setup_disk||lba>setup_disk->Media->LastBlock||
       EFI_ERROR(setup_disk->ReadBlocks(setup_disk,setup_media,lba,512,setup_buffer)))return NULL;
    return setup_buffer;
}
static EFI_BLOCK_IO *setup_io(EFI_HANDLE device,int partition){
    EFI_BLOCK_IO *io=NULL;
    if(EFI_ERROR(BS->HandleProtocol(device,&BlockIoProtocol,(VOID**)&io))||!io||!io->Media)return NULL;
    EFI_BLOCK_IO_MEDIA *m=io->Media;
    if(!m->MediaPresent||m->ReadOnly||m->RemovableMedia||m->LogicalPartition!=partition||
       m->BlockSize!=512||m->LastBlock==UINT64_MAX||m->IoAlign>4096||
       (m->IoAlign&&(UINTN)setup_buffer%m->IoAlign))return NULL;
    return io;
}
static int empty_target(EFI_HANDLE device){
    EFI_FILE_HANDLE root=LibOpenRoot(device);
    if(!root)return 0;
    EFI_FILE_SYSTEM_INFO *info=LibFileSystemInfo(root);
    int ok=info&&!info->ReadOnly&&info->FreeSpace>=16u*1024*1024&&
           !StrCmp(info->VolumeLabel,L"NATIVEOS");
    if(info)FreePool(info);
    // At a FAT root the first directory read must report end of directory.
    UINTN n=sizeof(setup_buffer);
    ok=ok&&!EFI_ERROR(root->Read(root,&n,setup_buffer))&&!n;
    root->Close(root);
    return ok;
}
static int setup_target(EFI_HANDLE device,InstallTarget *out){
    EFI_BLOCK_IO *part=setup_io(device,1);
    if(!part)return 0;
    EFI_DEVICE_PATH *path=DevicePathFromHandle(device),*node=path;
    EFI_HANDLE ctl=NULL,disk=NULL;
    EFI_PCI_IO_PROTOCOL *pci=NULL;
    UINT32 id[3];UINTN seg;
    if(!path||EFI_ERROR(BS->LocateDevicePath(&PciIoProtocol,&node,&ctl))||
       EFI_ERROR(BS->HandleProtocol(ctl,&PciIoProtocol,(VOID**)&pci))||!pci||
       EFI_ERROR(pci->GetLocation(pci,&seg,&out->bus,&out->slot,&out->function))||seg||
       EFI_ERROR(pci->Pci.Read(pci,EfiPciIoWidthUint32,0,3,id))||(id[2]>>8)!=0x010802||
       node->Type!=MESSAGING_DEVICE_PATH||node->SubType!=0x17||DevicePathNodeLength(node)!=16)return 0;
    UINT32 ns=u32le((UINT8*)node+4);
    node=NextDevicePathNode(node);
    if(node->Type!=MEDIA_DEVICE_PATH||node->SubType!=MEDIA_HARDDRIVE_DP||
       DevicePathNodeLength(node)!=42||!IsDevicePathEnd(NextDevicePathNode(node)))return 0;
    const UINT8 *hd=(const UINT8*)node;
    if(hd[40]!=2||hd[41]!=2)return 0;
    BootDisk d={.bytes=512,.part=u32le(hd+4),.first=u64le(hd+8),
                .count=u64le(hd+16),.read_one=setup_sector};
    cp(d.guid,hd+24,16);
    if(d.count!=part->Media->LastBlock+1)return 0;
    // Locate the containing namespace, never a controller with a similar name.
    EFI_DEVICE_PATH *copy=DuplicateDevicePath(path);
    if(!copy)return 0;
    EFI_DEVICE_PATH *end=(void*)((UINT8*)copy+(hd-(const UINT8*)path));
    SetDevicePathEndNode(end);
    EFI_DEVICE_PATH *rest=copy;
    int ok=!EFI_ERROR(BS->LocateDevicePath(&BlockIoProtocol,&rest,&disk))&&rest==end;
    FreePool(copy);
    if(!ok)return 0;
    setup_disk=setup_io(disk,0);
    if(!setup_disk)return 0;
    d.blocks=setup_disk->Media->LastBlock+1;
    setup_media=setup_disk->Media->MediaId;
    uint32_t serial=0;
    ok=portable_layout(&d,&serial);
    setup_disk=NULL;
    if(!ok)return 0;
    NativeProfile *m=&out->profile;
    *m=(NativeProfile){.magic={'N','A','T','I','V','E','0','1'},.first=d.first,.count=d.count,
                      .part=d.part,.serial=serial,.ns=ns};
    cp(m->guid,d.guid,16);
    m->crc=~crc_feed(~0u,(const UINT8*)m,offsetof(NativeProfile,crc));
    out->device=device;
    out->media=part->Media->MediaId;
    return profile_matches(&d,m);
}
static int install_target(EFI_HANDLE device,InstallTarget *out){
    return setup_target(device,out)&&empty_target(device);
}
static int write_new(EFI_FILE_HANDLE root,CHAR16 *path,const void *bytes,UINTN size){
    EFI_FILE_HANDLE f=NULL;
    EFI_STATUS r=root->Open(root,&f,path,EFI_FILE_MODE_READ,0);
    if(!EFI_ERROR(r)){f->Close(f);return 0;}
    if(r!=EFI_NOT_FOUND)return 0;
    UINT64 mode=EFI_FILE_MODE_READ|EFI_FILE_MODE_WRITE|EFI_FILE_MODE_CREATE;
    if(EFI_ERROR(root->Open(root,&f,path,mode,bytes?0:EFI_FILE_DIRECTORY)))return 0;
    int ok=1;
    if(bytes){
        UINTN n=size;
        ok=!EFI_ERROR(f->Write(f,&n,(VOID*)bytes))&&n==size&&!EFI_ERROR(f->Flush(f));
    }
    if(EFI_ERROR(f->Close(f)))ok=0;
    if(!ok||!bytes)return ok;
    if(EFI_ERROR(root->Open(root,&f,path,EFI_FILE_MODE_READ,0)))return 0;
    EFI_FILE_INFO *info=LibFileInfo(f);
    ok=info&&info->FileSize==size;
    if(info)FreePool(info);
    for(UINTN pos=0;ok&&pos<size;){
        UINTN n=size-pos<sizeof(setup_buffer)?size-pos:sizeof(setup_buffer),actual=n;
        ok=!EFI_ERROR(f->Read(f,&actual,setup_buffer))&&actual==n&&
            eq(setup_buffer,(const UINT8*)bytes+pos,n);
        pos+=n;
    }
    f->Close(f);
    return ok;
}
static CHAR16 setup_key(UINT64 timeout);
static void setup_title(CHAR16 *heading);
#include "update.h"

static int install_copy(EFI_LOADED_IMAGE *src,InstallTarget *selected){
    UINTN app_n=0,wall_n=0;
    const UINTN app_max=SYSTEM_MAX,wall_max=1920*1080*4;
    BaseSystem base;
    UINT8 *app=AllocatePool(app_max),*wall=AllocatePool(wall_max);
    EFI_FILE_HANDLE root=NULL;
    int ok=0;
    InstallTarget fresh={0};
    if(!app||!wall||!read_local(src,BOOT_FILE,app,app_max,&app_n)||
       !system_base(src,app,app_n,&base)||!install_target(selected->device,&fresh)||
       fresh.media!=selected->media||!eq((UINT8*)&fresh.profile,(UINT8*)&selected->profile,
          sizeof(fresh.profile)))goto finish;
    int wallpaper=read_local(src,PLATFORM_WALLPAPER,wall,wall_max,&wall_n)&&wall_n==wall_max;
    root=LibOpenRoot(fresh.device);
    // Publish the bootable file last. No raw sector writes, partition edits,
    // BootOrder changes, replacement of pre-existing files or copied keys.
    ok=root&&write_new(root,L"\\workspace",NULL,0)&&
       write_new(root,L"\\EFI",NULL,0)&&write_new(root,L"\\EFI\\NativeOS",NULL,0)&&
       write_new(root,L"\\EFI\\BOOT",NULL,0)&&
       write_new(root,PROFILE_FILE,&fresh.profile,sizeof(fresh.profile))&&
       write_new(root,SYSTEM_BASE,&base,sizeof(base))&&
       (!wallpaper||write_new(root,PLATFORM_WALLPAPER,wall,wall_n))&&
       (!seed_size||write_new(root,L"\\workspace\\native.cat",seed_data,seed_size))&&
       write_new(root,BOOT_FILE,app,app_n);
finish:
    if(root)root->Close(root);
    if(app)FreePool(app);
    if(wall)FreePool(wall);
    return ok;
}
static CHAR16 setup_key(UINT64 timeout){
    EFI_INPUT_KEY key;
    EFI_STATUS s=WaitForSingleEvent(ST->ConIn->WaitForKey,timeout);
    if(s==EFI_TIMEOUT)return 0;
    if(EFI_ERROR(s)||EFI_ERROR(ST->ConIn->ReadKeyStroke(ST->ConIn,&key))||key.ScanCode==SCAN_ESC)return 27;
    CHAR16 c=key.UnicodeChar;
    if(c>='a'&&c<='z')c-=32;
    return c?c:27;
}
static void setup_title(CHAR16 *heading){
    ST->ConOut->SetAttribute(ST->ConOut,EFI_LIGHTGRAY);
    ST->ConOut->ClearScreen(ST->ConOut);
    ST->ConOut->SetAttribute(ST->ConOut,EFI_LIGHTCYAN);
    Print(L"\r\n   NativeOS  " NATIVE_VERSION_W L"       /       %s\r\n\r\n",heading);
    ST->ConOut->SetAttribute(ST->ConOut,EFI_LIGHTGRAY);
}
static void setup_install(EFI_LOADED_IMAGE *src){
    setup_title(L"Install");
    if(!store_seed_ok(seed_data,seed_size)){
        Print(L"   Invalid signed Store catalogue. No changes made.\r\n"
              L"   Press any key to return.\r\n");
        setup_key(0);return;
    }
    EFI_HANDLE *volumes=NULL;
    UINTN count=0;
    InstallTarget targets[9]={0};
    unsigned found=0;
    if(!EFI_ERROR(BS->LocateHandleBuffer(ByProtocol,&FileSystemProtocol,NULL,&count,&volumes))){
        for(UINTN i=0;i<count&&found<9;i++){
            if(volumes[i]==src->DeviceHandle||!install_target(volumes[i],targets+found))continue;
            const InstallTarget *t=targets+found;
            found++;
            Print(L"   [%d]  NVMe %02x:%02x.%x   NS %d   partition %d   %ld MiB\r\n",
                found,t->bus,t->slot,t->function,t->profile.ns,t->profile.part,t->profile.count/2048);
        }
        FreePool(volumes);
    }
    if(!found){
        Print(L"   No eligible target. No changes made.\r\n\r\n"
              L"   Use an empty FAT32 EFI partition labelled NATIVEOS on a GPT NVMe\r\n"
              L"   drive with 512-byte sectors. Minimum 64 MiB. No formatting here.\r\n"
              L"   Press any key to return.\r\n");
        setup_key(0);return;
    }
    Print(L"\r\n   Select an empty partition by number. Esc cancels.\r\n");
    CHAR16 key=setup_key(0);
    if(key<'1'||key>'0'+found)return;
    InstallTarget *t=targets+(key-'1');
    Print(L"\r\n   Target %c   NATIVEOS    %g\r\n"
          L"   Create EFI\\BOOT\\BOOTX64.EFI, EFI\\NativeOS and workspace.\r\n"
          L"   Existing partitions and boot order stay unchanged.\r\n"
          L"   Type INSTALL to confirm. Any other key cancels.\r\n   > ",key,t->profile.guid);
    const CHAR16 *confirm=L"INSTALL";
    while(*confirm){
        if(setup_key(0)!=*confirm)return;
        Print(L"%c",*confirm++);
    }
    Print(L"\r\n\r\n   Copying and verifying...\r\n");
    if(install_copy(src,t)){
        Print(L"   Install verified. Remove the media and boot the selected NVMe.\r\n");
    }else Print(L"   Install failed. Inspect the target for incomplete files.\r\n");
    Print(L"   Press any key to return.\r\n");
    setup_key(0);
}
static EFI_STATUS portable_select(EFI_HANDLE image,EFI_LOADED_IMAGE *src){
    if(!src)return EFI_UNSUPPORTED;
    UINTN n=0;
    UINT8 flag[8];
    if(!read_local(src,MEDIA_FLAG,flag,sizeof flag,&n)){
        if(!read_local(src,PROFILE_FILE,(UINT8*)&binding,sizeof binding,&n)||
           n!=sizeof binding||!profile_valid(&binding))return EFI_LOAD_ERROR;
        system_boot(image,src);
        // No installed countdown. Accept an explicit pending U at startup.
        EFI_INPUT_KEY key;
        if(!EFI_ERROR(ST->ConIn->ReadKeyStroke(ST->ConIn,&key))&&
           (key.UnicodeChar=='u'||key.UnicodeChar=='U'))net_collect();
        return EFI_SUCCESS;
    }
    if(n!=sizeof flag||!eq(flag,(const UINT8*)"NATIVE21",8))return EFI_LOAD_ERROR;
    if(read_local(src,MEDIA_CATALOG,seed_data,SEED_MAX,&n))seed_size=(unsigned)n;
    live_mode=1;
    BS->SetWatchdogTimer(0,0,0,NULL);
    UINT64 timeout=80000000;
    for(;;){
        setup_title(L"UEFI x86-64");
        Print(L"   [Enter]  Run Live     Desktop and files in RAM\r\n"
              L"   [U]      Live online  Check the app catalogue with firmware HTTPS\r\n"
              L"   [I]      Install      Choose a dedicated empty NVMe partition\r\n"
              L"   [A]      Update       Apply a signed system release\r\n"
              L"   [R]      Roll back    Return to the previous system release\r\n"
              L"   [Esc]    Exit         Return to firmware\r\n\r\n");
        if(timeout)Print(L"   Live starts in 8 seconds. Internal disks stay untouched.\r\n");
        CHAR16 key=setup_key(timeout);
        if(!key||key=='\r'||key=='L')return EFI_SUCCESS;
        if(key=='U'){net_collect();return EFI_SUCCESS;}
        if(key==27)return EFI_ABORTED;
        timeout=0;
        if(key=='I')setup_install(src);
        if(key=='A'||key=='R')setup_system(src,key=='R');
    }
}
