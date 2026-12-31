// The firmware remains the authority for both EFI applications. This code
// never enrolls keys or changes SecureBoot, SetupMode, BootNext or Windows.
static EFI_HANDLE setup_image;
static int setup_flag(CHAR16 *name){
    UINT8 v=0;
    UINTN n=1;
    EFI_STATUS s=RT->GetVariable(name,&boot_global,NULL,&n,&v);
    return s==EFI_SUCCESS&&n==1&&v<=1?v:-1;
}
static EFI_STATUS setup_load(EFI_HANDLE device,CHAR16 *name,UINT8 *app,UINTN bytes,EFI_HANDLE *child){
    EFI_DEVICE_PATH *path=FileDevicePath(device,name);
    if(!path)return EFI_OUT_OF_RESOURCES;
    EFI_STATUS status=BS->LoadImage(FALSE,setup_image,path,app,bytes,child);
    FreePool(path);
    return status;
}
#include <efigpt.h>
#define WINDOWS_FILE L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi"
static EFI_HANDLE setup_windows(void){
    EFI_HANDLE *list=NULL,found=NULL;
    UINTN count=0;
    if(EFI_ERROR(BS->LocateHandleBuffer(ByProtocol,&FileSystemProtocol,NULL,&count,&list)))return NULL;
    for(UINTN i=0;i<count;i++){
        EFI_BLOCK_IO *io=NULL;
        if(EFI_ERROR(BS->HandleProtocol(list[i],&BlockIoProtocol,(VOID**)&io))||
           !io||!io->Media||io->Media->RemovableMedia||!io->Media->LogicalPartition)continue;
        EFI_GUID esp=EFI_PART_TYPE_EFI_SYSTEM_PART_GUID;
        VOID *marker=NULL;
        if(!storage_partition(setup_controller(DevicePathFromHandle(list[i])),NULL)||
           BS->HandleProtocol(list[i],&esp,&marker)!=EFI_SUCCESS)continue;
        EFI_FILE_HANDLE root=LibOpenRoot(list[i]),f=NULL;
        if(!root)continue;
        EFI_STATUS s=root->Open(root,&f,WINDOWS_FILE,EFI_FILE_MODE_READ,0);
        root->Close(root);
        if(EFI_ERROR(s))continue;
        f->Close(f);
        if(found){found=NULL;break;}
        found=list[i];
    }
    FreePool(list);
    return found;
}
static EFI_STATUS setup_start(EFI_HANDLE volume,CHAR16 *path){
    EFI_HANDLE child=NULL;
    EFI_STATUS s=setup_load(volume,path,NULL,0,&child);
    if(!EFI_ERROR(s)&&child)return BS->StartImage(child,NULL,NULL);
    if(child)BS->UnloadImage(child);
    return s;
}
