// Provisioned per installation. Never embed keys in the build.
static UINT8 console_keys[64];
static void *stack_top;
static int provisioned;
// NULL *buf requests an exact-sized allocation after checking the open file.
// A missing or invalid optional file (0) differs from allocation failure (-1).
static int read_bounded(EFI_LOADED_IMAGE *loaded,CHAR16 *path,UINT8 **buf,UINTN min,UINTN cap,UINTN *size){
    if(!loaded)return 0;
    EFI_FILE_HANDLE root=LibOpenRoot(loaded->DeviceHandle),file=NULL;
    if(!root)return 0;
    EFI_STATUS s=root->Open(root,&file,path,EFI_FILE_MODE_READ,0);
    root->Close(root);
    if(EFI_ERROR(s))return 0;
    EFI_FILE_INFO *info=LibFileInfo(file);
    UINT8 *data=*buf;
    UINTN len=cap;
    int ok=info&&!(info->Attribute&EFI_FILE_DIRECTORY)&&info->FileSize>=min&&info->FileSize<=cap;
    if(ok&&!data){
        len=info->FileSize;
        data=AllocatePool(len);
        if(!data)ok=-1;
    }
    if(ok>0)ok=!EFI_ERROR(file->Read(file,&len,data))&&len==info->FileSize;
    if(ok>0&&!*buf){
        // An exact-sized read alone cannot detect growth since LibFileInfo.
        UINT8 byte;
        UINTN extra=1;
        ok=!EFI_ERROR(file->Read(file,&extra,&byte))&&!extra;
    }
    if(info)FreePool(info);
    file->Close(file);
    if(ok>0){*buf=data;*size=len;}
    else if(!*buf&&data)FreePool(data);
    return ok;
}
static int read_local(EFI_LOADED_IMAGE *loaded,CHAR16 *path,UINT8 *buf,UINTN cap,UINTN *size){
    return buf&&read_bounded(loaded,path,&buf,1,cap,size)==1;
}
static int read_keys(EFI_LOADED_IMAGE *loaded){
    UINTN n=0;
#ifdef NATIVE_PORTABLE
    CHAR16 *path=L"\\EFI\\NativeOS\\Console.key";
#else
    CHAR16 *path=L"\\EFI\\OptiPlexLab\\Console.key";
#endif
    if(!read_local(loaded,path,console_keys,sizeof(console_keys),&n)||
       n!=sizeof(console_keys))return 0;
    UINT8 empty[32]={0};
    return !eq(console_keys,empty,32)&&!eq(console_keys+32,empty,32);
}
