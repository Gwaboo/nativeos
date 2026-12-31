enum { recovery=0 };
#include "../efi/windows.h"
#define DISPLAY_OP_LIMIT 1024
#include "../display/chooser.h"

static EFI_STATUS native(void){
    EFI_LOADED_IMAGE *li=NULL;
    EFI_HANDLE child=NULL;
    EFI_STATUS s=BS->HandleProtocol(self,&LoadedImageProtocol,(VOID**)&li);
    if(EFI_ERROR(s)) return s;
    EFI_DEVICE_PATH *dp=FileDevicePath(li->DeviceHandle,L"\\EFI\\OptiPlexLab\\Native.efi");
    if(!dp)return EFI_OUT_OF_RESOURCES;
    s=BS->LoadImage(FALSE,self,dp,NULL,0,&child);
    FreePool(dp);
    if(!EFI_ERROR(s))s=BS->StartImage(child,NULL,NULL);
    else if(child)BS->UnloadImage(child);
    return s;
}
EFI_STATUS efi_main(EFI_HANDLE image,EFI_SYSTEM_TABLE *sys){
    InitializeLib(image,sys);
    self=image;out=ST->ConOut;
    setup_init();
    unsigned delay=2;
    for(;;){
        CHAR16 c=setup_choice(MENU_LAB,1,delay);
        delay=0;
        if(c==27)return EFI_SUCCESS;
        if(c=='W'||c=='2')break;
        if(!c||c=='N'||c=='1'){
            EFI_STATUS s=native();
            Print(L"\r\n  NativeOS unavailable (%r). Starting Windows.\r\n",s);
            break;
        }
    }
    windows();
    return EFI_SUCCESS;
}
