// Private state provisioned on this Dell only. Never embed keys in the build.
static UINT8 console_keys[64];
static void *stack_top;
static int provisioned;
static int read_local(EFI_LOADED_IMAGE *loaded,CHAR16 *path,UINT8 *buf,UINTN cap,UINTN *size){
    if(!loaded)return 0;
    EFI_FILE_HANDLE root=LibOpenRoot(loaded->DeviceHandle),key=NULL;
    if(!root)return 0;
    EFI_STATUS s=root->Open(root,&key,path,EFI_FILE_MODE_READ,0);
    root->Close(root);
    if(EFI_ERROR(s))return 0;
    EFI_FILE_INFO *info=LibFileInfo(key);
    UINTN len=cap;
    int ok=info&&info->FileSize&&info->FileSize<=cap&&
        !EFI_ERROR(key->Read(key,&len,buf))&&len==info->FileSize;
    if(info)FreePool(info);
    key->Close(key);
    if(ok)*size=len;
    return ok;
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
