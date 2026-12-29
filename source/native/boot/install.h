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
    UINT32 media,unit;
} InstallTarget;
#include "panel.h"
static EFI_HANDLE setup_source;
#include "disk/device.h"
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
    EFI_DEVICE_PATH *path=DevicePathFromHandle(device),*node=setup_controller(path,out);
    EFI_HANDLE disk=NULL;
    if(!node)return 0;
    UINT32 ns=out->profile.ns;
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
    if(!ok||!setup_other_disk(disk))return 0;
    setup_disk=setup_io(disk,0);
    if(!setup_disk)return 0;
    d.blocks=setup_disk->Media->LastBlock+1;
    setup_media=setup_disk->Media->MediaId;
    uint32_t serial=0;
    ok=portable_layout(&d,&serial);
    setup_disk=NULL;
    if(!ok)return 0;
    NativeProfile *m=&out->profile;
    setup_profile(m,&d,ns,serial);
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
#include "choice.h"
#include "update.h"

enum { INSTALL_WALL_BYTES=1920*1080*4 };
typedef struct {BaseSystem base;UINT8 *app,*wall;} InstallMedia;
static int install_load(EFI_LOADED_IMAGE *src,InstallMedia *m){
    UINTN n;
    return read_bounded(src,BOOT_FILE,&m->app,512,SYSTEM_MAX,&n)==1&&
           system_base(src,m->app,n,&m->base)&&setup_loadable(src,m->app,n)&&
           read_bounded(src,PLATFORM_WALLPAPER,&m->wall,INSTALL_WALL_BYTES,INSTALL_WALL_BYTES,&n)>=0;
}
static void install_free(InstallMedia *m){
    if(m->app)FreePool(m->app);
    if(m->wall)FreePool(m->wall);
}
static int install_copy(EFI_LOADED_IMAGE *src,InstallTarget *selected){
    InstallMedia media={0};
    EFI_FILE_HANDLE root=NULL;
    int ok=0;
    InstallTarget fresh={0};
    if(!install_load(src,&media)||!install_target(selected->device,&fresh)||
       fresh.media!=selected->media||!eq((UINT8*)&fresh.profile,(UINT8*)&selected->profile,
          sizeof(fresh.profile)))goto finish;
    root=LibOpenRoot(fresh.device);
    // Publish the bootable file last. No raw sector writes, partition edits,
    // BootOrder changes, replacement of pre-existing files or copied keys.
    ok=root&&write_new(root,L"\\workspace",NULL,0)&&
       write_new(root,L"\\EFI",NULL,0)&&write_new(root,L"\\EFI\\NativeOS",NULL,0)&&
       write_new(root,L"\\EFI\\BOOT",NULL,0)&&
       write_new(root,PROFILE_FILE,&fresh.profile,sizeof(fresh.profile))&&
       write_new(root,SYSTEM_BASE,&media.base,sizeof media.base)&&
       (!media.wall||write_new(root,PLATFORM_WALLPAPER,media.wall,INSTALL_WALL_BYTES))&&
       (!seed_size||write_new(root,L"\\workspace\\native.cat",seed_data,seed_size))&&
       write_new(root,BOOT_FILE,media.app,media.base.bytes);
finish:
    if(root)root->Close(root);
    install_free(&media);
    return ok;
}
static CHAR16 setup_read(void){
    EFI_INPUT_KEY key;
    if(EFI_ERROR(ST->ConIn->ReadKeyStroke(ST->ConIn,&key))||key.ScanCode==SCAN_ESC)return 27;
    if(key.ScanCode==SCAN_UP||key.ScanCode==SCAN_DOWN)return (CHAR16)(0x100+key.ScanCode);
    CHAR16 c=key.UnicodeChar;
    if(c>='a'&&c<='z')c-=32;
    return c?c:27;
}
static CHAR16 setup_key(UINT64 timeout){
    if(!timeout)setup_panel();
    EFI_STATUS s=WaitForSingleEvent(ST->ConIn->WaitForKey,timeout);
    return s==EFI_TIMEOUT?0:EFI_ERROR(s)?27:setup_read();
}
static void setup_title(CHAR16 *heading){
    ST->ConOut->SetAttribute(ST->ConOut,EFI_LIGHTGRAY);
    ST->ConOut->ClearScreen(ST->ConOut);
    setup_page(heading);
    ST->ConOut->SetAttribute(ST->ConOut,EFI_LIGHTCYAN);
    Print(L"\r\n   NativeOS  " NATIVE_VERSION_W L"       /       %s\r\n\r\n",heading);
    ST->ConOut->SetAttribute(ST->ConOut,EFI_LIGHTGRAY);
    Print(L"   Secure Boot   %s\r\n\r\n",setup_secure==1?L"On":setup_secure==0?L"Off":L"Unknown");
}
#include "disk/menu.h"
#include "screen.h"
static void setup_install(EFI_LOADED_IMAGE *src){
    setup_title(L"Install");
    if(!store_seed_ok(seed_data,seed_size)){
        setup_note(L"   Invalid signed Store catalogue. No changes made.\r\n"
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
            setup_note(L"   [%d]  ",found);
            setup_identity(t);
            setup_note(L"   partition %d   %ld MiB\r\n",t->profile.part,t->profile.count/2048);
        }
        FreePool(volumes);
    }
    if(!found){
        setup_note(L"   No eligible target. No changes made.\r\n\r\n"
              L"   Prepared volumes need an empty FAT32 ESP labelled NATIVEOS.\r\n");
    }else setup_note(L"\r\n   Select an empty partition by number.\r\n");
    setup_note(L"   [D] Partition a drive    [Esc] Cancel\r\n");
    CHAR16 key=setup_key(0);
    if(key=='D'){drive_install(src);return;}
    if(key<'1'||key>'0'+found)return;
    InstallTarget *t=targets+(key-'1');
    setup_note(L"\r\n   Target %c   NATIVEOS    %g\r\n"
          L"   Create EFI\\BOOT\\BOOTX64.EFI, EFI\\NativeOS and workspace.\r\n"
          L"   Existing partitions and boot order stay unchanged.\r\n",key,t->profile.guid);
    if(!setup_confirm(L"INSTALL"))return;
    setup_title(L"Install   /   Save");
    setup_note(L"\r\n   Copying and verifying...\r\n");
    setup_panel();
    if(install_copy(src,t))setup_complete(&t->profile);
    else{
        setup_note(L"   Install stopped. Inspect the target for incomplete files.\r\n"
              L"   Press any key to return.\r\n");
        setup_key(0);
    }
}
static EFI_STATUS portable_select(EFI_HANDLE image,EFI_LOADED_IMAGE *src){
    if(!src||!src->DeviceHandle)return EFI_UNSUPPORTED;
    setup_source=src->DeviceHandle;
    setup_image=image;
    setup_secure=setup_flag(L"SecureBoot");
    if(setup_secure==1&&setup_flag(L"SetupMode")!=0)setup_secure=-1;
    UINTN n=0;
    UINT8 flag[8];
    BS->SetWatchdogTimer(0,0,0,NULL);
    if(!read_local(src,MEDIA_FLAG,flag,sizeof flag,&n)){
        if(!read_local(src,PROFILE_FILE,(UINT8*)&binding,sizeof binding,&n)||
           n!=sizeof binding||!profile_valid(&binding))return EFI_LOAD_ERROR;
        if(!system_child(src)){
            EFI_STATUS choice=installed_choice();
            if(choice!=EFI_SUCCESS)return choice;
            system_boot(image,src);
        }
        return EFI_SUCCESS;
    }
    if(n!=sizeof flag||!eq(flag,(const UINT8*)"NATIVE21",8))return EFI_LOAD_ERROR;
    seed_size=read_local(src,MEDIA_CATALOG,seed_data,sizeof seed_data,&n)?(unsigned)n:0;
    live_mode=1;
    unsigned timeout=8;
    for(;;){
        setup_title(L"UEFI x86-64");
        Print(L"   [Enter]  Run Live     Desktop and files in RAM\r\n"
              L"   [U]      Live online  Check the app catalogue with firmware HTTPS\r\n"
              L"   [D]      Install      Choose space on an NVMe or SATA drive\r\n"
              L"   [I]      Prepared     Choose an empty NATIVEOS partition\r\n"
              L"   [A]      Update       Apply a signed system release\r\n"
              L"   [R]      Roll back    Return to the previous system release\r\n"
              L"   [Esc]    Exit         Return to firmware\r\n\r\n");
        if(timeout)Print(L"   Live starts in 8 seconds. Internal disks stay untouched.\r\n");
        form.title[0]=0;
        CHAR16 key=setup_choice(1,0,timeout);
        if(!key||key=='\r'||key=='L')return EFI_SUCCESS;
        if(key=='U'){net_collect();return EFI_SUCCESS;}
        if(key==27)return EFI_ABORTED;
        timeout=0;
        if(key=='D')drive_install(src);
        if(key=='I')setup_install(src);
        if(setup_restart){
            setup_note(L"\r\n   Remove the installation media before restarting.\r\n\r\n"
                       L"   [R] Restart\r\n"
                       L"   [Esc] Return to firmware\r\n");
            do{key=setup_key(0);}while(key!='R'&&key!=27);
            if(key=='R')RT->ResetSystem(EfiResetCold,EFI_SUCCESS,0,NULL);
            return EFI_ABORTED;
        }
        if(key=='A'||key=='R')setup_system(src,key=='R');
    }
}
