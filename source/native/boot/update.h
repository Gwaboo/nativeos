// Offline OS updates for dedicated portable installations. The originally
// installed BOOTX64.EFI is both the loader and a complete recovery desktop.
// It is never edited. Each alternate image has a detached, last-written
// signature. A partial copy is ineligible even if its directory entry exists.
#define SYSTEM_BASE L"\\EFI\\NativeOS\\Base.bin"
#define SYSTEM_UPDATE L"\\EFI\\NativeOS\\Update.sig"
enum { SYSTEM_MAX=8*1024*1024 };
static CHAR16 *const system_efi[]={L"\\EFI\\NativeOS\\BankA.efi",L"\\EFI\\NativeOS\\BankB.efi"};
static CHAR16 *const system_sig[]={L"\\EFI\\NativeOS\\BankA.sig",L"\\EFI\\NativeOS\\BankB.sig"};
static const UINT8 system_magic[8]={'N','S','Y','S','0','1','\r','\n'};
typedef struct {
    UINT8 magic[8];
    UINT32 generation,bytes;
    UINT8 digest[32];
} BaseSystem;
typedef struct {
    BaseSystem release;
    UINT8 reserved[224],signature[64];
} SystemRelease;
_Static_assert(sizeof(BaseSystem)==48&&sizeof(SystemRelease)==336&&
               offsetof(SystemRelease,signature)==272,"signed system release ABI");
extern void boot_image_sha256(const UINT8 *,UINTN,UINT8 *);

static int system_signed(const SystemRelease *r){
    static const UINT8 blank[224];
    const BaseSystem *b=&r->release;
    return eq(b->magic,(const UINT8*)"NUPD01\r\n",8)&&b->generation&&
           b->bytes>=512&&b->bytes<=SYSTEM_MAX&&eq(r->reserved,blank,sizeof blank)&&
           native_manifest_valid(store_root,(const UINT8*)r);
}
static int system_verify(const BaseSystem *b,const UINT8 *image,UINTN bytes){
    if(bytes!=b->bytes||bytes<512||bytes>SYSTEM_MAX||image[0]!='M'||image[1]!='Z')return 0;
    UINT8 digest[32];
    boot_image_sha256(image,bytes,digest);
    return eq(b->digest,digest,sizeof digest);
}
// A failed read is never evidence that a bank can be reused.
static int system_read(EFI_FILE_HANDLE root,CHAR16 *path,void *data,UINTN size){
    UINT8 *buf=data;
    return boot_read_file(root,path,&buf,size,size,&size);
}
typedef struct {
    BaseSystem base,bank[2];
    int active;
} SystemBanks;
static UINT8 *system_scan(EFI_FILE_HANDLE root,SystemBanks *out){
    *out=(SystemBanks){.active=-1};
    BaseSystem *base=&out->base,*bank=out->bank;
    if(system_read(root,SYSTEM_BASE,base,sizeof *base)!=1||!eq(base->magic,system_magic,8)||
       base->bytes<512||base->bytes>SYSTEM_MAX)return NULL;
    for(unsigned i=0;i<2;i++){
        SystemRelease release;
        int r=system_read(root,system_sig[i],&release,sizeof release);
        if(r==1&&system_signed(&release)&&release.release.generation>base->generation)
            bank[i]=release.release;
    }
    unsigned slot=bank[1].generation>bank[0].generation;
    for(unsigned i=0;i<2&&bank[slot].generation;i++,slot^=1){
        BaseSystem *b=bank+slot;
        UINT8 *image=AllocatePool(b->bytes);
        if(!image)return NULL;
        int r=system_read(root,system_efi[slot],image,b->bytes);
        if(r==1&&system_verify(b,image,b->bytes)){
            out->active=(int)slot;
            return image;
        }else{
            FreePool(image);
            *b=(BaseSystem){0};
        }
    }
    return NULL;
}
// The parent always supplies the checked bytes to LoadImage. Do not reopen
// by filename between verification and execution. Keep the volume device
// path for the child's independent drive binding checks. Its load option
// only suppresses recursive chaining and confers no write permission.
static UINT8 child_tag[8]={'N','S','L','O','T','0','1',0};
static int system_child(const EFI_LOADED_IMAGE *src){
    return src->LoadOptionsSize==sizeof child_tag&&src->LoadOptions&&
           eq(src->LoadOptions,child_tag,sizeof child_tag);
}
static void system_boot(EFI_LOADED_IMAGE *src){
    EFI_FILE_HANDLE root=LibOpenRoot(src->DeviceHandle);
    if(!root)return;
    SystemBanks state;
    UINT8 *efi=system_scan(root,&state);
    root->Close(root);
    if(!efi)return;
    unsigned slot=state.active;
    EFI_HANDLE child=NULL;
    EFI_STATUS status=setup_load(src->DeviceHandle,system_efi[slot],efi,state.bank[slot].bytes,&child);
    FreePool(efi);
    EFI_LOADED_IMAGE *loaded=NULL;
    if(!EFI_ERROR(status)&&child&&
       !EFI_ERROR(BS->HandleProtocol(child,&LoadedImageProtocol,(VOID**)&loaded))&&loaded&&
       loaded->DeviceHandle==src->DeviceHandle){
        loaded->LoadOptions=child_tag;
        loaded->LoadOptionsSize=sizeof child_tag;
        Print(L"   Starting verified NativeOS generation %d\r\n",state.bank[slot].generation);
        BS->StartImage(child,NULL,NULL);
    }else if(child)BS->UnloadImage(child);
    Print(L"   Update did not start. Using the original installation.\r\n");
}
