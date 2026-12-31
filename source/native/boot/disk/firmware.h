#include "plan.h"
typedef struct {
    InstallTarget identity;
    char model[41],serial[21];
    EFI_BLOCK_IO *raw;
    UINT64 blocks;
    UINT64 first,count,progress;
    unsigned bytes,saving,aborted;
} SetupDrive;
static int drive_open(EFI_HANDLE handle,SetupDrive *d){
    EFI_BLOCK_IO *b=setup_io(handle,0);
    if(!b||!setup_other_disk(handle))return 0;
    InstallTarget t={.device=handle,.media=b->Media->MediaId};
    EFI_DEVICE_PATH *end=setup_target_path(DevicePathFromHandle(handle),&t,b->Media->RemovableMedia);
    if(!end||!IsDevicePathEnd(end))return 0;
    if(!d)return 1; // Filtering needs only the controller path, no IDENTIFY command.
    d->bytes=b->Media->BlockSize;d->raw=b;d->blocks=b->Media->LastBlock+1;d->identity=t;
    setup_disk_name(&t,setup->buffer,d->model,d->serial);
    return 1;
}
static int drive_same(SetupDrive *d){
    SetupDrive other={0};
    InstallTarget *a=&d->identity,*b=&other.identity;
    return drive_open(a->device,&other)&&other.bytes==d->bytes&&other.raw==d->raw&&other.blocks==d->blocks&&
        a->media==b->media&&a->bus==b->bus&&a->slot==b->slot&&a->function==b->function&&
        a->profile.ram==b->profile.ram&&a->profile.ns==b->profile.ns&&a->unit==b->unit&&
        same_bytes((UINT8 *)d->model,(UINT8 *)other.model,sizeof d->model)&&
        same_bytes((UINT8 *)d->serial,(UINT8 *)other.serial,sizeof d->serial);
}
static int drive_present(const SetupDrive *d){
    EFI_BLOCK_IO_MEDIA *m=d->raw->Media;
    return setup_present(m,0)&&m->BlockSize==d->bytes&&m->MediaId==d->identity.media&&m->LastBlock==d->blocks-1;
}
static int drive_sync(void *ctx){
    SetupDrive *d=ctx;
    return d->saving&&drive_present(d)&&d->raw->FlushBlocks(d->raw)==EFI_SUCCESS;
}
static int drive_io(SetupDrive *d,int wr,UINT64 lba,unsigned n,UINT8 *data){
    if(!n||lba>=d->blocks||n>d->blocks-lba||(wr&&!d->saving)||d->aborted)return 0;
    while(n){
        if(!drive_present(d))return 0;
        // Full scans use the page-aligned plan scratch directly. Only small
        // misaligned records need to pass through the shared setup page.
        UINTN align=d->raw->Media->IoAlign;
        int direct=align<=1||!((UINTN)data%align);
        unsigned batch=(direct?DP_SCRATCH:sizeof setup->buffer)/d->bytes;
        unsigned part=n<batch?n:batch,len=part*d->bytes;
        UINT8 *buf=direct?data:setup->buffer;
        if(wr&&!direct)CopyMem(buf,data,len);
        EFI_STATUS s=wr?d->raw->WriteBlocks(d->raw,d->identity.media,lba,len,buf):
                        d->raw->ReadBlocks(d->raw,d->identity.media,lba,len,buf);
        if(s!=EFI_SUCCESS)return 0;
        if(!wr&&!direct)CopyMem(data,buf,len);
        n-=part;data+=len;lba+=part;
        if(!wr&&len==DP_SCRATCH&&d->progress&&lba>=d->progress){
            setup_note(L"\r   Checked %ld / %ld MiB   ",lba/disk_mib(d->bytes),d->blocks/disk_mib(d->bytes));
            d->progress=lba+256*disk_mib(d->bytes);
            if(!d->saving){
                EFI_INPUT_KEY key;
                if(!EFI_ERROR(ST->ConIn->ReadKeyStroke(ST->ConIn,&key))&&key.ScanCode==SCAN_ESC){
                    d->aborted=1;return 0;
                }
            }
        }
    }
    return 1;
}
static int drive_read(void *d,uint64_t lba,unsigned n,uint8_t *b){return drive_io(d,0,lba,n,b);}
static int drive_write(void *d,uint64_t lba,unsigned n,const uint8_t *b){return drive_io(d,1,lba,n,(UINT8*)b);}
static int drive_partition_io(void *ctx,int wr,uint32_t rel,unsigned n,uint8_t *b){
    SetupDrive *d=ctx;
    return d->count<=UINT32_MAX&&rel<d->count&&n<=d->count-rel&&drive_io(d,wr,d->first+rel,n,b);
}
static int drive_ids(UINT8 id[32]){
    EFI_GUID guid=EFI_RNG_PROTOCOL_GUID;
    EFI_RNG_PROTOCOL *rng=NULL;
    if(EFI_ERROR(BS->LocateProtocol(&guid,NULL,(VOID**)&rng))||!rng||
       EFI_ERROR(rng->GetRNG(rng,NULL,32,id))){
        if(!(cpu_leaf(1,0).c&(1u<<30)))return 0;
        for(unsigned i=0;i<4;i++){
            UINT64 value;UINT8 ok;
            unsigned tries=10;
            do{__asm__ volatile("rdrand %0;setc %1":"=r"(value),"=qm"(ok)::"cc");}while(!ok&&--tries);
            if(!ok)return 0;
            CopyMem(id+i*8,&value,8);
        }
    }
    if(dp_zero(id,16)||dp_zero(id+16,16)||eq(id,id+16,16))return 0;
    for(unsigned i=0;i<32;i+=16){
        id[i+7]=(id[i+7]&15)|0x40;
        id[i+8]=(id[i+8]&63)|0x80;
    }
    return 1;
}
// Both the signed release checks and firmware image load run before saving.
// The only pointer handed to FatFs is scoped to the new partition.
static const char *drive_save(EFI_LOADED_IMAGE *src,SetupDrive *d,DiskPlan *p,const DiskIO *io){
    InstallMedia media __attribute__((cleanup(install_free)))={0};
    NativeProfile m;
    if(!store_seed_ok(seed_data,seed_size)||!install_load(src,&media))
        return "Invalid install media or unavailable memory. No writes.";
    if(!drive_same(d))return "Drive changed. No writes.";
    BootDisk disk={.bytes=d->bytes,.part=p->part,.blocks=d->blocks,.first=p->first,
                   .count=p->count,.read_one=setup_sector};
    cp(disk.guid,p->guid,16);
    setup_profile(&m,&disk,d->identity.profile.ns,u32le(p->guid),d->identity.profile.ram);
    if(!profile_matches(&disk,&m))return "Unsupported volume. No writes.";
    setup_note(L"   Rechecking disk and saving changes. Keep power connected.\r\n");
    setup_panel();
    d->saving=1;
    if(p->blank)d->progress=256*disk_mib(d->bytes);
    const char *err=disk_apply(p,io);
    d->progress=0;
    if(err)return err;
    setup_note(L"\r\n   Primary and backup GPT verified. Creating NATIVEOS...\r\n");
    setup_panel();
    d->first=m.first;d->count=m.count;
    InstallSink sink={d,drive_partition_io,drive_sync,(UINT32)m.count,m.first<=UINT32_MAX?(UINT32)m.first:0,m.serial,d->bytes};
    err=install_publish(&media,&m,NULL,&sink,p->scratch);
    if(!err){
        uint32_t serial=0;
        if(!drive_same(d)||!drive_sync(d)||!dp_verify(p,io,1)||
           !setup_layout(d->raw,d->identity.media,&disk,&serial)||serial!=m.serial)
            err="Post-install disk validation failed";
    }
    if(err){
        const char *undo=drive_same(d)?disk_restore(p,io):"Drive changed. Inspect disk before booting.";
        setup_note(L"   %a\r\n",err);
        err=undo?undo:"Original partition metadata restored. New data may remain in free space.";
    }else{
        setup_note(L"   Refreshed GPT, FAT32 and all files verified.\r\n"
              L"   Partition %d   %ld MiB\r\n   %g\r\n",m.part,m.count/disk_mib(d->bytes),m.guid);
        setup_complete(&m);
    }
    return err;
}
