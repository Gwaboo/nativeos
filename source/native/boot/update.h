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
// A source build may intentionally have no release signature. A malformed
// signature on release media must never silently become a development install.
static int system_base(EFI_LOADED_IMAGE *src,const UINT8 *efi,UINTN size,BaseSystem *out){
    if(size<512||size>SYSTEM_MAX||efi[0]!='M'||efi[1]!='Z')return 0;
    EFI_FILE_HANDLE root=LibOpenRoot(src->DeviceHandle);
    if(!root)return 0;
    SystemRelease release;
    int r=system_read(root,SYSTEM_UPDATE,&release,sizeof release);
    root->Close(root);
    if(!r){
        out->generation=0;
        out->bytes=(UINT32)size;
        boot_image_sha256(efi,size,out->digest);
    }else{
        if(r!=1||!system_signed(&release)||!system_verify(&release.release,efi,size))return 0;
        *out=release.release;
    }
    cp(out->magic,system_magic,8);
    return 1;
}
typedef struct {
    BaseSystem base;
    UINT32 generation[2];
    int active;
} SystemBanks;
static int system_record(EFI_FILE_HANDLE root,BaseSystem *base){
    return system_read(root,SYSTEM_BASE,base,sizeof(*base))==1&&
        eq(base->magic,system_magic,8)&&base->bytes>=512&&base->bytes<=SYSTEM_MAX;
}
static int system_header(EFI_FILE_HANDLE root,unsigned slot,UINT32 floor,BaseSystem *out){
    SystemRelease release;
    int r=system_read(root,system_sig[slot],&release,sizeof release);
    if(r!=1)return r==BOOT_IO?-1:0;
    if(!system_signed(&release)||release.release.generation<=floor)return 0;
    *out=release.release;
    return 1;
}
static int system_image(EFI_FILE_HANDLE root,unsigned slot,const BaseSystem *b,UINT8 *efi){
    int r=system_read(root,system_efi[slot],efi,b->bytes);
    if(r!=1)return r==BOOT_IO?-1:0;
    return system_verify(b,efi,b->bytes);
}
static int system_scan(EFI_FILE_HANDLE root,UINT8 *efi,SystemBanks *out){
    *out=(SystemBanks){.active=-1};
    if(!system_record(root,&out->base))return 0;
    UINT32 top=out->base.generation;
    for(unsigned i=0;i<2;i++){
        BaseSystem b;
        int r=system_header(root,i,out->base.generation,&b);
        if(r==1)r=system_image(root,i,&b,efi);
        if(r<0)return 0;
        if(!r)continue;
        out->generation[i]=b.generation;
        if(b.generation>top){top=b.generation;out->active=(int)i;}
    }
    return 1;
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
    // Read only the two small commitments on a normal boot. Allocate and
    // hash the exact selected image once. Try the prior bank on corruption.
    BaseSystem base,bank[2]={0};
    if(!system_record(root,&base)){root->Close(root);return;}
    for(unsigned i=0;i<2;i++)system_header(root,i,base.generation,bank+i);
    unsigned slot=bank[1].generation>bank[0].generation;
    UINT8 *efi=NULL;
    for(unsigned i=0;i<2&&bank[slot].generation;i++,slot^=1){
        efi=AllocatePool(bank[slot].bytes);
        if(!efi)break;
        if(system_image(root,slot,bank+slot,efi)==1)break;
        FreePool(efi);
        efi=NULL;
    }
    root->Close(root);
    if(!efi)return;
    EFI_HANDLE child=NULL;
    EFI_STATUS status=setup_load(src->DeviceHandle,system_efi[slot],efi,bank[slot].bytes,&child);
    FreePool(efi);
    EFI_LOADED_IMAGE *loaded=NULL;
    if(!EFI_ERROR(status)&&child&&
       !EFI_ERROR(BS->HandleProtocol(child,&LoadedImageProtocol,(VOID**)&loaded))&&loaded&&
       loaded->DeviceHandle==src->DeviceHandle){
        loaded->LoadOptions=child_tag;
        loaded->LoadOptionsSize=sizeof child_tag;
        Print(L"   Starting verified NativeOS generation %d\r\n",bank[slot].generation);
        BS->StartImage(child,NULL,NULL);
    }else if(child)BS->UnloadImage(child);
    Print(L"   Update did not start. Using the original installation.\r\n");
}

// A valid volume profile is necessary but insufficient. Refuse unexpected
// top-level directories, other boot managers or Windows EFI files, even if
// a disk was relabelled and someone copied the profile onto it.
static int system_directory(EFI_FILE_HANDLE root,CHAR16 *path,const CHAR16 **allow,unsigned required){
    EFI_FILE_HANDLE dir=NULL;
    if(EFI_ERROR(root->Open(root,&dir,path,EFI_FILE_MODE_READ,0)))return 0;
    int ok=0;
    unsigned seen=0;
    for(;;){
        UINTN n=sizeof setup_buffer;
        if(EFI_ERROR(dir->Read(dir,&n,setup_buffer)))break;
        if(!n){ok=(seen&required)==required;break;}
        EFI_FILE_INFO *info=(EFI_FILE_INFO*)setup_buffer;
        if(n<SIZE_OF_EFI_FILE_INFO+2||n%2||setup_buffer[n-1]||setup_buffer[n-2])break;
        if(!StrCmp(info->FileName,L".")||!StrCmp(info->FileName,L".."))continue;
        unsigned i=0;
        while(allow[i]&&StriCmp(info->FileName,allow[i]+1))i++;
        if(!allow[i]||(seen&(1u<<i))||
           (allow[i][0]=='/')!=!!(info->Attribute&EFI_FILE_DIRECTORY))break;
        seen|=1u<<i;
    }
    dir->Close(dir);
    return ok;
}
static int system_target(EFI_FILE_HANDLE root,const InstallTarget *target,UINT8 *efi,SystemBanks *state){
    NativeProfile profile;
    static const CHAR16 *top[]={L"/EFI",L"/workspace",NULL};
    static const CHAR16 *efi_dirs[]={L"/BOOT",L"/NativeOS",NULL};
    static const CHAR16 *boot[]={L"-BOOTX64.EFI",NULL};
    static const CHAR16 *native[]={L"-Volume.bin",L"-Base.bin",L"-Console.key",L"-Alpine.bgrx",
        L"-BankA.efi",L"-BankA.sig",L"-BankB.efi",L"-BankB.sig",NULL};
    return system_read(root,PROFILE_FILE,&profile,sizeof profile)==1&&
        eq((UINT8*)&profile,(const UINT8*)&target->profile,sizeof profile)&&
        system_directory(root,L"\\",top,3)&&system_directory(root,L"\\EFI",efi_dirs,3)&&
        system_directory(root,L"\\EFI\\BOOT",boot,1)&&
        system_directory(root,L"\\EFI\\NativeOS",native,3)&&system_scan(root,efi,state)&&
        system_read(root,BOOT_FILE,efi,state->base.bytes)==1&&system_verify(&state->base,efi,state->base.bytes);
}
// Discovery and commit use the same volume checks. The caller owns the
// validated root, so writes never need to reopen a device by its handle.
static EFI_FILE_HANDLE setup_volume(EFI_HANDLE device,InstallTarget *target,UINT8 *efi,SystemBanks *state){
    if(!setup_partition(device,target))return NULL;
    EFI_FILE_HANDLE root=LibOpenRoot(device);
    if(!root)return NULL;
    EFI_FILE_SYSTEM_INFO *info=LibFileSystemInfo(root);
    int ok=info&&!info->ReadOnly&&!StrCmp(info->VolumeLabel,L"NATIVEOS")&&
           (state||info->FreeSpace>=16u*1024*1024);
    if(info)FreePool(info);
    if(ok&&state)ok=system_target(root,target,efi,state);
    else if(ok){
        // At an empty FAT root the first read must report end of directory.
        UINTN n=sizeof setup_buffer;
        ok=!EFI_ERROR(root->Read(root,&n,setup_buffer))&&!n;
    }
    if(!ok)root->Close(root);
    return ok?root:NULL;
}
static EFI_FILE_HANDLE setup_reopen(const InstallTarget *selected,UINT8 *efi,const SystemBanks *before){
    InstallTarget fresh={0};
    SystemBanks now;
    EFI_FILE_HANDLE root=setup_volume(selected->device,&fresh,efi,before?&now:NULL);
    if(!root)return NULL;
    if(fresh.media==selected->media&&
       eq((UINT8*)&fresh.profile,(const UINT8*)&selected->profile,sizeof fresh.profile)&&
       (!before||eq((UINT8*)&now,(const UINT8*)before,sizeof now)))return root;
    root->Close(root);
    return NULL;
}
static int system_unlink(EFI_FILE_HANDLE root,CHAR16 *path,int optional){
    EFI_FILE_HANDLE file=NULL;
    EFI_STATUS status=root->Open(root,&file,path,EFI_FILE_MODE_READ|EFI_FILE_MODE_WRITE,0);
    if(status==EFI_NOT_FOUND)return optional;
    return status==EFI_SUCCESS&&file->Delete(file)==EFI_SUCCESS;
}
static int system_commit(EFI_LOADED_IMAGE *src,const InstallTarget *selected,const SystemBanks *before,
                         const SystemRelease *update,UINT8 *efi){
    int rollback=!update;
    int active=before->active;
    if(rollback&&active<0)return 0;
    EFI_FILE_HANDLE root=setup_reopen(selected,efi,before);
    if(!root)return 0;
    int ok;
    if(rollback){
        // Withdraw just the newest commitment. Its image is inert without it.
        ok=system_unlink(root,system_sig[active],0);
    }else{
        unsigned slot=active==0?1:0;
        UINTN size;
        ok=system_signed(update)&&update->release.generation>before->base.generation&&
           update->release.generation>before->generation[0]&&update->release.generation>before->generation[1]&&
           read_local(src,BOOT_FILE,efi,SYSTEM_MAX,&size)&&system_verify(&update->release,efi,size)&&
           setup_loadable(src,efi,size);
        EFI_FILE_SYSTEM_INFO *info=ok?LibFileSystemInfo(root):NULL;
        ok=info&&info->FreeSpace>=update->release.bytes+131072u&&
           system_unlink(root,system_sig[slot],1)&&system_unlink(root,system_efi[slot],1)&&
           write_new(root,system_efi[slot],efi,update->release.bytes)&&
           write_new(root,system_sig[slot],update,sizeof(*update));
        if(info)FreePool(info);
    }
    SystemBanks now;
    EFI_BLOCK_IO *part=setup_io(selected->device,1);
    ok=ok&&part&&part->Media->MediaId==selected->media&&!EFI_ERROR(part->FlushBlocks(part))&&
        system_scan(root,efi,&now)&&
        (rollback?(now.active!=active&&!now.generation[active]):
                  (now.active>=0&&now.generation[now.active]==update->release.generation));
    root->Close(root);
    return ok;
}
enum { SETUP_TARGETS=9 };
// Prepared installs require an empty volume. Updates and rollbacks retain
// the bank snapshot for a second validation immediately before committing.
static unsigned setup_targets(InstallTarget *targets,SystemBanks *states,UINT8 *efi,UINT32 generation){
    EFI_HANDLE *volumes=NULL;
    UINTN count=0;
    if(EFI_ERROR(BS->LocateHandleBuffer(ByProtocol,&FileSystemProtocol,NULL,&count,&volumes)))return 0;
    unsigned found=0;
    for(UINTN i=0;i<count&&found<SETUP_TARGETS;i++){
        if(volumes[i]==setup_source)continue;
        InstallTarget *t=targets+found;
        SystemBanks *s=states?states+found:NULL;
        EFI_FILE_HANDLE root=setup_volume(volumes[i],t,efi,s);
        if(!root)continue;
        root->Close(root);
        UINT32 from=0,to=generation;
        if(s){
            from=s->active<0?s->base.generation:s->generation[s->active];
            if(!to){
                if(s->active<0)continue;
                to=s->generation[1-s->active];
                if(!to)to=s->base.generation;
            }else if(to<=from)continue;
        }
        setup_note(L"   [%d]  ",++found);
        setup_identity(t);
        if(states)setup_note(L"   partition %d   %d -> %d\r\n",t->profile.part,from,to);
        else setup_note(L"   partition %d   %ld MiB\r\n",t->profile.part,t->profile.count/2048);
    }
    FreePool(volumes);
    return found;
}
static void setup_system(EFI_LOADED_IMAGE *src,int rollback){
    setup_title(rollback?L"Roll back":L"Update");
    UINT8 *efi=AllocatePool(SYSTEM_MAX);
    UINTN size;
    SystemRelease update;
    if(!efi){setup_note(L"   Insufficient memory. No changes made.\r\n");goto done;}
    if(!rollback){
        if(!read_local(src,SYSTEM_UPDATE,(UINT8*)&update,sizeof update,&size)||size!=sizeof update||
           !system_signed(&update)||!read_local(src,BOOT_FILE,efi,SYSTEM_MAX,&size)||
           !system_verify(&update.release,efi,size)){
            setup_note(L"   No valid signed system release. No changes made.\r\n");goto done;
        }
        setup_note(L"   Verified release generation %d\r\n\r\n",update.release.generation);
    }
    InstallTarget targets[SETUP_TARGETS]={0};
    SystemBanks states[SETUP_TARGETS];
    unsigned found=setup_targets(targets,states,efi,rollback?0:update.release.generation);
    if(!found){setup_note(L"   No eligible installed release. No changes made.\r\n");goto done;}
    setup_note(L"\r\n   Select an installation by number. Esc cancels.\r\n");
    CHAR16 key=setup_key(0);
    if(key<'1'||key>'0'+found)goto cancel;
    unsigned index=key-'1';
    setup_note(L"\r\n   NATIVEOS   %g\r\n"
          L"   Your workspace and the original boot file stay in place.\r\n",targets[index].profile.guid);
    if(!setup_confirm(rollback?L"ROLLBACK":L"UPDATE"))goto cancel;
    setup_note(L"\r\n   Checking the selected installation...\r\n");
    setup_panel();
    if(system_commit(src,targets+index,states+index,rollback?NULL:&update,efi))
        setup_note(L"   %s verified. Remove media and boot the selected drive.\r\n",rollback?L"Rollback":L"Update");
    else setup_note(L"   Verification failed. Check the installation before retrying.\r\n");
done:
    setup_pause();
cancel:
    if(efi)FreePool(efi);
}
