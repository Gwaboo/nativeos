// The firmware remains the authority for both EFI applications. This code
// never enrolls keys or changes SecureBoot, SetupMode, BootNext or Windows.
static EFI_HANDLE setup_image;
static int setup_secure;
static int setup_flag(CHAR16 *name){
    UINT8 v=0;
    UINTN n=1;
    EFI_STATUS s=RT->GetVariable(name,&boot_global,NULL,&n,&v);
    return s==EFI_SUCCESS&&n==1&&v<=1?v:-1;
}
static int setup_loadable(EFI_LOADED_IMAGE *src,UINT8 *app,UINTN bytes){
    EFI_DEVICE_PATH *path=FileDevicePath(src->DeviceHandle,BOOT_FILE);
    if(!path)return 0;
    EFI_HANDLE h=NULL;
    EFI_STATUS r=BS->LoadImage(FALSE,setup_image,path,app,bytes,&h);
    FreePool(path);
    if(h)BS->UnloadImage(h);
    if(EFI_ERROR(r)||!h){
        setup_note(L"   Firmware refused the EFI image (%r). No changes made.\r\n",r);
        return 0;
    }
    return 1;
}
static int setup_confirm(const CHAR16 *word){
    setup_note(L"   Type %s to confirm. Any other key cancels.\r\n   > ",word);
    while(*word){
        if(setup_key(0)!=*word)return 0;
        setup_note(L"%c",*word++);
    }
    setup_note(L"\r\n");
    return 1;
}
// EFI_LOAD_OPTION with a short-form GPT HD() plus File() device path.
// Firmware resolves this by partition number and unique partition GUID.
static unsigned setup_option(UINT8 *out,const NativeProfile *m){
    const CHAR16 name[]=L"NativeOS",file[]=BOOT_FILE;
    unsigned bytes=42+4+sizeof file+4;
    SetMem(out,6+sizeof name+bytes,0);
    out[0]=LOAD_OPTION_ACTIVE;
    out[4]=(UINT8)bytes;out[5]=(UINT8)(bytes>>8);
    __builtin_memcpy(out+6,name,sizeof name);
    UINT8 *hd=out+6+sizeof name;
    hd[0]=MEDIA_DEVICE_PATH;hd[1]=MEDIA_HARDDRIVE_DP;hd[2]=42;
    __builtin_memcpy(hd+4,&m->part,4);__builtin_memcpy(hd+8,&m->first,8);__builtin_memcpy(hd+16,&m->count,8);
    __builtin_memcpy(hd+24,m->guid,16);hd[40]=hd[41]=2;
    hd[42]=MEDIA_DEVICE_PATH;hd[43]=MEDIA_FILEPATH_DP;hd[44]=4+sizeof file;
    __builtin_memcpy(hd+46,file,sizeof file);
    EFI_DEVICE_PATH *end=(void*)(hd+46+sizeof file);
    SetDevicePathEndNode(end);
    return 6+sizeof name+bytes;
}
static int setup_var_is(CHAR16 *name,void *expected,UINTN size){
    UINT8 v[1024];UINTN n=sizeof v;UINT32 attr=0;
    EFI_STATUS s=RT->GetVariable(name,&boot_global,&attr,&n,v);
    if(!size)return s==EFI_NOT_FOUND;
    return s==EFI_SUCCESS&&n==size&&attr==7&&eq(v,expected,n);
}
static int setup_register(const NativeProfile *m){
    UINT16 order[512],next=0;
    UINTN n=sizeof order-2,k=sizeof next;
    UINT32 attr=0;
    EFI_STATUS s=RT->GetVariable(L"BootOrder",&boot_global,&attr,&n,order);
    if(s==EFI_NOT_FOUND)n=0;
    else if(s!=EFI_SUCCESS||attr!=7||!n||(n&1))return 0;
    EFI_STATUS ns=RT->GetVariable(L"BootNext",&boot_global,NULL,&k,&next);
    if(ns!=EFI_NOT_FOUND&&(ns!=EFI_SUCCESS||k!=2))return 0;
    UINT8 opt[160];CHAR16 var[16];
    unsigned len=setup_option(opt,m);
    for(unsigned i=0;i<n/2;i++){
        boot_name(3,order[i],var);
        if(setup_var_is(var,opt,len))return 1;
    }
    for(unsigned id=0;id<1024;id++){
        if(ns==EFI_SUCCESS&&id==next)continue;
        unsigned i=0;
        while(i<n/2&&order[i]!=id)i++;
        if(i<n/2)continue;
        boot_name(3,id,var);
        if(!setup_var_is(var,NULL,0))continue;
        if(!setup_var_is(L"BootOrder",order,n)||
           RT->SetVariable(var,&boot_global,7,len,opt)!=EFI_SUCCESS||
           !setup_var_is(var,opt,len))return 0;
        order[n/2]=(UINT16)id;
        if(setup_var_is(L"BootOrder",order,n)&&
           RT->SetVariable(L"BootOrder",&boot_global,7,n+2,order)==EFI_SUCCESS&&
           setup_var_is(L"BootOrder",order,n+2))return 1;
        // Remove only our own entry if firmware left the old order intact.
        if(setup_var_is(L"BootOrder",order,n)&&setup_var_is(var,opt,len))
            RT->SetVariable(var,&boot_global,0,0,NULL);
        return 0;
    }
    return 0;
}
static int setup_restart;
static void setup_complete(const NativeProfile *m){
    setup_restart=1;
    setup_note(L"\r\n   Install verified.\r\n\r\n"
               L"   [B] Add NativeOS last in the UEFI boot order\r\n"
               L"   [Esc] Skip and leave boot entries unchanged\r\n");
    CHAR16 key;
    do{key=setup_key(0);}while(key!='B'&&key!=27);
    int confirmed=0;
    if(key=='B'){
        setup_title(L"Install   /   Add boot entry");
        setup_note(L"   NativeOS    Partition %d    %ld MiB\r\n"
                   L"   %g\r\n\r\n"
                   L"   Add NativeOS after the existing boot entries.\r\n"
                   L"   Your current default will stay first.\r\n\r\n",
                   m->part,m->count/2048,m->guid);
        confirmed=setup_confirm(L"BOOT");
    }
    setup_title(L"Install   /   Complete");
    setup_note(L"   NativeOS is installed on partition %d.\r\n"
               L"   %g\r\n\r\n",m->part,m->guid);
    if(!confirmed)setup_note(L"   Boot entries unchanged.\r\n");
    else if(setup_register(m))setup_note(L"   UEFI entry verified.\r\n   Existing order preserved.\r\n");
    else setup_note(L"   Registration unconfirmed.\r\n   Inspect firmware boot options.\r\n");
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
        InstallTarget t={0};
        EFI_DEVICE_PATH *hd=setup_controller(DevicePathFromHandle(list[i]),&t);
        if(!hd||hd->Type!=MEDIA_DEVICE_PATH||hd->SubType!=MEDIA_HARDDRIVE_DP||
           DevicePathNodeLength(hd)!=42||!IsDevicePathEnd(NextDevicePathNode(hd))||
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
static EFI_STATUS setup_start_windows(EFI_HANDLE volume){
    EFI_DEVICE_PATH *path=FileDevicePath(volume,WINDOWS_FILE);
    if(!path)return EFI_OUT_OF_RESOURCES;
    EFI_HANDLE child=NULL;
    EFI_STATUS s=BS->LoadImage(FALSE,setup_image,path,NULL,0,&child);
    FreePool(path);
    if(!EFI_ERROR(s)&&child)return BS->StartImage(child,NULL,NULL);
    if(child)BS->UnloadImage(child);
    return s;
}
