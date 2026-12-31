// Portable builds only. This chooser runs before ExitBootServices. The
// default path never enumerates installation targets or opens a write handle.
#define MEDIA_FLAG L"\\EFI\\NativeOS\\Live.txt"
#define BOOT_FILE L"\\EFI\\BOOT\\BOOTX64.EFI"
#define PROFILE_FILE L"\\EFI\\NativeOS\\Volume.bin"
#define MEDIA_CATALOG L"\\EFI\\NativeOS\\Native.cat"
#include "panel.h"
#include "disk/device.h"
#include "choice.h"
#include "update.h"

// One firmware-loaded host image for both modes. Secure Boot may ignore command lines.
// A volatile variable carries the selection, source GUID and optional release.
static EFI_STATUS setup_host(EFI_LOADED_IMAGE *src,CHAR16 key){
    static EFI_GUID vendor={0xa724b9f6,0x2eaf,0x43bd,{0xa1,0x86,0xb8,0x60,0x76,0x55,0x93,0x72}};
    UINT8 request[1+16+32+sizeof(SystemRelease)]={0};
    UINTN len=49;
    request[0]=(UINT8)key;
    if(key!='G'){
        EFI_DEVICE_PATH *path=DevicePathFromHandle(src->DeviceHandle);
        if(!path)return EFI_UNSUPPORTED;
        for(;!IsDevicePathEnd(path);path=NextDevicePathNode(path))
            if(path->Type==MEDIA_DEVICE_PATH&&path->SubType==MEDIA_HARDDRIVE_DP&&
               DevicePathNodeLength(path)==42&&((UINT8*)path)[41]==2)
                cp(request+1,(UINT8*)path+24,16);
        if(key=='D'||key=='I'||key=='A'){
            UINT8 *efi=NULL;UINTN bytes=0;
            if(!store_seed_ok(seed_data,seed_size)||
               read_bounded(src,BOOT_FILE,&efi,512,SYSTEM_MAX,&bytes)!=1)return EFI_LOAD_ERROR;
            EFI_HANDLE test=NULL;
            EFI_STATUS status=setup_load(src->DeviceHandle,BOOT_FILE,efi,bytes,&test);
            boot_image_sha256(efi,bytes,request+17);
            FreePool(efi);
            if(test)BS->UnloadImage(test);
            if(EFI_ERROR(status)||!test)return EFI_LOAD_ERROR;
            EFI_FILE_HANDLE root=LibOpenRoot(src->DeviceHandle);
            if(!root)return EFI_DEVICE_ERROR;
            int r=system_read(root,SYSTEM_UPDATE,request+len,sizeof(SystemRelease));
            root->Close(root);
            if(r<0)return EFI_LOAD_ERROR;
            if(r==1)len+=sizeof(SystemRelease);
        }
    }
    EFI_STATUS s=RT->SetVariable(L"NativeHost",&vendor,6,len,request);
    if(EFI_ERROR(s))return s;
    Print(L"   Loading NativeOS %s...\r\n",key=='G'?L"Debug":L"Install");
    return setup_start(src->DeviceHandle,L"\\EFI\\NativeOS\\Host.efi");
}
#include "screen.h"
static EFI_STATUS setup_menu(EFI_LOADED_IMAGE *src,EFI_HANDLE win){
    unsigned delay=live_mode?8:2;
    for(;;){
        CHAR16 key=setup_choice(live_mode?MENU_LIVE:MENU_INSTALLED,win!=NULL,delay);
        delay=0;
        if(!key)return EFI_SUCCESS;
        if(key=='U'){net_collect();return EFI_SUCCESS;}
        if(key==27)return EFI_ABORTED;
        if(!live_mode){
            if(key=='N'||key=='1')return EFI_SUCCESS;
            if(win&&(key=='W'||key=='2')){
                EFI_STATUS r=setup_start(win,WINDOWS_FILE);
                setup_title(L"Windows Boot Manager");
                Print(L"   Returned to NativeOS (%r). Press any key.\r\n",r);
                setup_key(0);
            }
            continue;
        }
        if(key=='L')return EFI_SUCCESS;
        if(key=='X')return EFI_ABORTED;
        if(key=='D')key='G';
        else if(key=='I'){
            key=setup_choice(MENU_INSTALL,0,0);
            if(key!='D'&&key!='I'&&key!='P'&&key!='E'&&key!='A'&&key!='R')continue;
        }else continue;
        EFI_STATUS status=setup_host(src,key);
        Print(L"   Media host returned (%r). Press any key.\r\n",status);
        setup_key(0);

    }
}
static EFI_STATUS portable_select(EFI_HANDLE image,EFI_LOADED_IMAGE *src){
    if(!src||!src->DeviceHandle)return EFI_UNSUPPORTED;
    setup_image=image;
    setup_secure=setup_flag(L"SecureBoot");
    if(setup_secure==1&&setup_flag(L"SetupMode")!=0)setup_secure=-1;
    UINTN n=0;
    UINT8 flag[8];
    BS->SetWatchdogTimer(0,0,0,NULL);
    if(!read_local(src,MEDIA_FLAG,flag,sizeof flag,&n)){
        if(!read_local(src,PROFILE_FILE,(UINT8*)&binding,sizeof binding,&n)||
           n!=sizeof binding||!profile_valid(&binding))return EFI_LOAD_ERROR;
        if(binding.ram){
            seed_size=read_local(src,L"\\workspace\\native.cat",seed_data,sizeof seed_data,&n)?(unsigned)n:0;
            if(!store_seed_ok(seed_data,seed_size))seed_size=0;
        }
        if(system_child(src)){
            if(binding.ram)live_mode=LIVE_DIRECT;
            return EFI_SUCCESS;
        }
    }else{
        if(n!=sizeof flag)return EFI_LOAD_ERROR;
        int hosted=eq(flag,(const UINT8*)"NATIVEVM",8);
        if(!hosted&&!eq(flag,(const UINT8*)"NATIVE21",8))return EFI_LOAD_ERROR;
        seed_size=read_local(src,MEDIA_CATALOG,seed_data,sizeof seed_data,&n)?(unsigned)n:0;
        live_mode=hosted?LIVE_HOSTED:LIVE_DIRECT;
        if(hosted)return EFI_SUCCESS;
    }
    EFI_STATUS choice=setup_menu(src,live_mode?NULL:setup_windows());
    if(choice==EFI_SUCCESS&&!live_mode){
        system_boot(src);
        if(binding.ram)live_mode=LIVE_DIRECT;
    }
    return choice;
}
