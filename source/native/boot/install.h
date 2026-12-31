// Portable builds only. This chooser runs before ExitBootServices. The
// default path never enumerates installation targets or opens a write handle.
#define MEDIA_FLAG L"\\EFI\\NativeOS\\Live.txt"
#define BOOT_FILE L"\\EFI\\BOOT\\BOOTX64.EFI"
#define SETUP_FILE L"\\EFI\\NativeOS\\Setup.efi"
#define PROFILE_FILE L"\\EFI\\NativeOS\\Volume.bin"
#define MEDIA_CATALOG L"\\EFI\\NativeOS\\Native.cat"
#include "../../display/chooser.h"
#include "disk/device.h"
#include "choice.h"
#include "update.h"

// One firmware-loaded host image for both modes. Secure Boot may ignore command lines.
// A volatile variable carries the selection, source GUID and optional release.
static EFI_STATUS setup_host(EFI_LOADED_IMAGE *src,CHAR16 key,CHAR16 *app){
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
               read_bounded(src,app,&efi,512,SYSTEM_MAX,&bytes)!=1)return EFI_LOAD_ERROR;
            EFI_HANDLE test=NULL;
            EFI_STATUS status=setup_load(src->DeviceHandle,app,efi,bytes,&test);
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
    return setup_start(src->DeviceHandle,L"\\EFI\\NativeOS\\Host.efi");
}
static EFI_STATUS setup_menu(EFI_LOADED_IMAGE *src,EFI_HANDLE win){
    SetupAction rows[3];
    SetupMenu installed=installed_menu(rows,win!=NULL,1);
    unsigned delay=live_mode?8:2;
    for(;;){
        CHAR16 key=setup_choice(live_mode?&media_menu:&installed,delay);
        delay=0;
        switch(key){
        case 'U':net_collect();return EFI_SUCCESS;
        case 'N':case 'L':return EFI_SUCCESS;
        case 'X':case 27:return EFI_ABORTED;
        case 'W':{
            EFI_STATUS r=setup_start(win,WINDOWS_FILE);
            setup_title(L"Windows Boot Manager");
            Print(L"   Returned to NativeOS (%r). Press any key.\r\n",r);
            setup_ack();
            continue;
        }
        case 'D':key='G';break;
        case 'I':
            key=setup_choice(&install_menu,0);
            if(key=='B'||key==27)continue;
            break;
        default:continue;
        }
        EFI_STATUS status=setup_host(src,key,BOOT_FILE);
        Print(L"   Media host returned (%r). Press any key.\r\n",status);
        setup_ack();
    }
}
static EFI_STATUS portable_select(EFI_HANDLE image,EFI_LOADED_IMAGE *src){
    if(!src||!src->DeviceHandle)return EFI_UNSUPPORTED;
    setup_image=image;
    setup_init();
    UINTN n=0;
    UINT8 flag[8];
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
        // Limine has already collected the user's choice on universal media.
        if(src->LoadOptions&&src->LoadOptionsSize==sizeof L"NativeOS-D"){
            CHAR16 *opt=src->LoadOptions;
            if(!opt[10]&&!StrCmp(opt,L"NativeOS-D"))return setup_host(src,'G',SETUP_FILE);
            if(!opt[10]&&!StrCmp(opt,L"NativeOS-I")){
                CHAR16 key=setup_choice(&install_menu,0);
                if(key=='B'||key==27)return EFI_ABORTED;
                return setup_host(src,key,SETUP_FILE);
            }
        }
    }
    EFI_STATUS choice=setup_menu(src,live_mode?NULL:setup_windows());
    if(choice==EFI_SUCCESS&&!live_mode){
        system_boot(src);
        if(binding.ram)live_mode=LIVE_DIRECT;
    }
    return choice;
}
