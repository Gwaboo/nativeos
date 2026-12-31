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
    BaseSystem base,bank[2];
    int active;
} SystemBanks;
// Boot reads the newest usable bank only. Update supplies a scratch buffer
// and must check both banks, failing closed on I/O errors before any write.
static UINT8 *system_scan(EFI_FILE_HANDLE root,SystemBanks *out,UINT8 *scratch){
    *out=(SystemBanks){.active=-1};
    BaseSystem *base=&out->base,*bank=out->bank;
    if(system_read(root,SYSTEM_BASE,base,sizeof *base)!=1||!eq(base->magic,system_magic,8)||
       base->bytes<512||base->bytes>SYSTEM_MAX)return NULL;
    for(unsigned i=0;i<2;i++){
        SystemRelease release;
        int r=system_read(root,system_sig[i],&release,sizeof release);
        if(scratch&&r==BOOT_IO)return NULL;
        if(r==1&&system_signed(&release)&&release.release.generation>base->generation)
            bank[i]=release.release;
    }
    unsigned slot=bank[1].generation>bank[0].generation;
    for(unsigned i=0;i<2&&bank[slot].generation;i++,slot^=1){
        BaseSystem *b=bank+slot;
        UINT8 *image=scratch?scratch:AllocatePool(b->bytes);
        if(!image)return NULL;
        int r=system_read(root,system_efi[slot],image,b->bytes);
        if(r==1&&system_verify(b,image,b->bytes)){
            if(out->active<0)out->active=(int)slot;
            if(!scratch)return image;
        }else{
            if(!scratch)FreePool(image);
            else if(r==BOOT_IO)return NULL;
            *b=(BaseSystem){0};
        }
    }
    return scratch;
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
    UINT8 *efi=system_scan(root,&state,NULL);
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

// A valid volume profile is necessary but insufficient. Refuse unexpected
// top-level directories, other boot managers or Windows EFI files, even if
// a disk was relabelled and someone copied the profile onto it.
static int system_directory(EFI_FILE_HANDLE root,CHAR16 *path,const CHAR16 **allow,unsigned required){
    EFI_FILE_HANDLE dir=NULL;
    if(EFI_ERROR(root->Open(root,&dir,path,EFI_FILE_MODE_READ,0)))return 0;
    int ok=0;
    unsigned seen=0;
    for(;;){
        UINTN n=sizeof setup->buffer;
        if(EFI_ERROR(dir->Read(dir,&n,setup->buffer)))break;
        if(!n){ok=(seen&required)==required;break;}
        EFI_FILE_INFO *info=(EFI_FILE_INFO*)setup->buffer;
        if(n<SIZE_OF_EFI_FILE_INFO+2||n%2||setup->buffer[n-1]||setup->buffer[n-2])break;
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
        system_directory(root,L"\\EFI\\NativeOS",native,3)&&system_scan(root,state,efi)&&
        system_read(root,BOOT_FILE,efi,state->base.bytes)==1&&system_verify(&state->base,efi,state->base.bytes);
}
// The selection binds the device and its verified banks together. A commit
// must re-read the same snapshot, then write through that checked root.
typedef struct { InstallTarget disk; SystemBanks state; } SetupVolume;
static EFI_FILE_HANDLE setup_volume(EFI_HANDLE device,SetupVolume *out,UINT8 *efi,const SetupVolume *expected){
    if(!setup_partition(device,&out->disk))return NULL;
    EFI_FILE_HANDLE root=LibOpenRoot(device);
    if(!root)return NULL;
    EFI_FILE_SYSTEM_INFO *info=LibFileSystemInfo(root);
    int ok=info&&!info->ReadOnly&&!StrCmp(info->VolumeLabel,L"NATIVEOS")&&
           (efi||info->FreeSpace>=16u*1024*1024);
    if(info)FreePool(info);
    if(ok&&efi)ok=system_target(root,&out->disk,efi,&out->state);
    else if(ok){
        // At an empty FAT root the first read must report end of directory.
        UINTN n=sizeof setup->buffer;
        ok=!EFI_ERROR(root->Read(root,&n,setup->buffer))&&!n;
    }
    if(ok&&expected)ok=out->disk.media==expected->disk.media&&
        eq((UINT8*)&out->disk.profile,(const UINT8*)&expected->disk.profile,sizeof out->disk.profile)&&
        (!efi||eq((UINT8*)&out->state,(const UINT8*)&expected->state,sizeof out->state));
    if(!ok)root->Close(root);
    return ok?root:NULL;
}
static int system_unlink(EFI_FILE_HANDLE root,CHAR16 *path,int optional){
    EFI_FILE_HANDLE file=NULL;
    EFI_STATUS status=root->Open(root,&file,path,EFI_FILE_MODE_READ|EFI_FILE_MODE_WRITE,0);
    if(status==EFI_NOT_FOUND)return optional;
    return status==EFI_SUCCESS&&file->Delete(file)==EFI_SUCCESS;
}
static UINT32 system_current(const SystemBanks *s){
    return s->active<0?s->base.generation:s->bank[s->active].generation;
}
static int system_commit(EFI_LOADED_IMAGE *src,const SetupVolume *selected,const SystemRelease *update,UINT8 *efi){
    SetupVolume fresh;
    int active=selected->state.active;
    if(!update&&active<0)return 0;
    EFI_FILE_HANDLE root=setup_volume(selected->disk.device,&fresh,efi,selected);
    if(!root)return 0;
    int ok;
    if(!update){
        // Withdraw just the newest commitment. Its image is inert without it.
        ok=system_unlink(root,system_sig[active],0);
    }else{
        unsigned slot=active==0?1:0;
        UINTN size;
        ok=system_signed(update)&&update->release.generation>system_current(&fresh.state)&&
           read_local(src,BOOT_FILE,efi,SYSTEM_MAX,&size)&&system_verify(&update->release,efi,size)&&
           setup_loadable(src,efi,size);
        EFI_FILE_SYSTEM_INFO *info=ok?LibFileSystemInfo(root):NULL;
        ok=info&&info->FreeSpace>=update->release.bytes+131072u&&
           system_unlink(root,system_sig[slot],1)&&system_unlink(root,system_efi[slot],1)&&
           write_new(root,system_efi[slot],efi,update->release.bytes)&&
           write_new(root,system_sig[slot],update,sizeof(*update));
        if(info)FreePool(info);
    }
    SystemBanks *now=&fresh.state;
    EFI_BLOCK_IO *part=setup_io(fresh.disk.device,1);
    ok=ok&&part&&part->Media->MediaId==fresh.disk.media&&!EFI_ERROR(part->FlushBlocks(part))&&
        system_scan(root,now,efi)&&(update?now->active>=0&&system_current(now)==update->release.generation:
                                    now->active!=active&&!now->bank[active].generation);
    root->Close(root);
    return ok;
}
enum { SETUP_TARGETS=9 };
// Prepared installs require an empty volume. Updates and rollbacks retain
// the bank snapshot for a second validation immediately before committing.
static unsigned setup_targets(SetupVolume *targets,UINT8 *efi,UINT32 generation,int register_only){
    EFI_HANDLE *volumes=NULL;
    UINTN count=0;
    if(EFI_ERROR(BS->LocateHandleBuffer(ByProtocol,&FileSystemProtocol,NULL,&count,&volumes)))return 0;
    unsigned found=0;
    for(UINTN i=0;i<count&&found<SETUP_TARGETS;i++){
        if(volumes[i]==setup_source)continue;
        EFI_FILE_HANDLE root=setup_volume(volumes[i],targets+found,efi,NULL);
        if(!root)continue;
        root->Close(root);
        InstallTarget *t=&targets[found].disk;
        UINT32 from=0,to=generation;
        if(efi&&!register_only){
            const SystemBanks *s=&targets[found].state;
            from=system_current(s);
            if(!to){
                if(s->active<0)continue;
                to=s->bank[1-s->active].generation;
                if(!to)to=s->base.generation;
            }else if(to<=from)continue;
        }
        setup_note(L"   [%d]  ",++found);
        setup_identity(t);
        if(efi&&!register_only)setup_note(L"   partition %d   %d -> %d\r\n",t->profile.part,from,to);
        else setup_note(L"   partition %d   %ld MiB\r\n",t->profile.part,t->profile.count/disk_mib(profile_bytes(&t->profile)));
    }
    FreePool(volumes);
    return found;
}
static void setup_system(EFI_LOADED_IMAGE *src,CHAR16 action){
    int repair=action=='E',rollback=action=='R';
    setup_title(repair?L"UEFI boot menu":rollback?L"Roll back":L"Update");
    UINT8 *efi=AllocatePool(SYSTEM_MAX);
    UINTN size;
    SystemRelease update;
    if(!efi){setup_note(L"   Insufficient memory. No changes made.\r\n");goto done;}
    if(action=='A'){
        if(!read_local(src,SYSTEM_UPDATE,(UINT8*)&update,sizeof update,&size)||size!=sizeof update||
           !system_signed(&update)||!read_local(src,BOOT_FILE,efi,SYSTEM_MAX,&size)||
           !system_verify(&update.release,efi,size)){
            setup_note(L"   No valid signed system release. No changes made.\r\n");goto done;
        }
        setup_note(L"   Verified release generation %d\r\n\r\n",update.release.generation);
    }
    SetupVolume targets[SETUP_TARGETS];
    unsigned found=setup_targets(targets,efi,action=='A'?update.release.generation:0,repair);
    if(!found){setup_note(L"   No eligible installed release. No changes made.\r\n");goto done;}
    setup_note(L"\r\n   Select an installation by number. Esc cancels.\r\n");
    CHAR16 key=setup_key(0);
    if(key<'1'||key>'0'+found)goto cancel;
    SetupVolume *selected=targets+(key-'1');
    setup_note(L"\r\n   NATIVEOS   %g\r\n"
          L"   Your workspace and the original boot file stay in place.\r\n",selected->disk.profile.guid);
    if(repair){
        setup_note(L"   Add NativeOS after existing entries. Keep the current default.\r\n");
        if(!setup_confirm(L"BOOT"))goto cancel;
        SetupVolume fresh;
        EFI_FILE_HANDLE root=setup_volume(selected->disk.device,&fresh,efi,selected);
        if(root)root->Close(root);
        if(root&&setup_register(&fresh.disk.profile))setup_note(L"   UEFI entry verified.\r\n");
        else setup_note(L"   Unable to verify the installation or boot entry.\r\n");
        goto done;
    }
    if(!setup_confirm(rollback?L"ROLLBACK":L"UPDATE"))goto cancel;
    setup_note(L"\r\n   Checking the selected installation...\r\n");
    setup_panel();
    if(system_commit(src,selected,rollback?NULL:&update,efi))
        setup_note(L"   %s verified. Remove media and boot the selected drive.\r\n",rollback?L"Rollback":L"Update");
    else setup_note(L"   Verification failed. Check the installation before retrying.\r\n");
done:
    setup_pause();
cancel:
    if(efi)FreePool(efi);
}
