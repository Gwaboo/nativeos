#include "firmware.h"

static void drive_label(const SetupDrive *d){
    setup_identity(&d->identity);
    setup_note(L"   %ld MiB   %d B/sector\r\n",d->blocks/disk_mib(d->bytes),d->bytes);
    if(d->model[0]||d->serial[0])setup_note(L"   %a   %a\r\n",d->model,d->serial);
}
// Both disk and free-space screens use the same page-relative keys.
enum { DRIVE_PAGE=5, DRIVE_REFRESH=-1, DRIVE_CANCEL=-2, DRIVE_REDRAW=-3 };
static INTN drive_pick(UINTN *first,UINTN count,unsigned *rows,unsigned parts){
    if(count>DRIVE_PAGE)setup_note(L"  [n/p] Page");
    setup_note(L"\r\n");
    CHAR16 c=setup_key(0);
    if(c==27)return DRIVE_CANCEL;
    if(c=='R')return DRIVE_REFRESH;
    if(c=='N'&&*first+DRIVE_PAGE<count)*first+=DRIVE_PAGE;
    if(c=='P'&&*first>=DRIVE_PAGE)*first-=DRIVE_PAGE;
    if(c=='T'&&rows)*rows=*rows+DRIVE_PAGE<parts?*rows+DRIVE_PAGE:0;
    if(c>='1'&&c<'1'+DRIVE_PAGE&&*first+c-'1'<count)return *first+c-'1';
    return DRIVE_REDRAW;
}
static int choose_drive(SetupDrive *d){
    UINTN n=0;EFI_HANDLE *list=NULL;
    if(EFI_ERROR(BS->LocateHandleBuffer(ByProtocol,&BlockIoProtocol,NULL,&n,&list)))return DRIVE_CANCEL;
    UINTN count=0;
    for(UINTN i=0;i<n;i++)if(drive_open(list[i],NULL))list[count++]=list[i];
    INTN index;
    UINTN page=0;
    do{
        setup_title(L"Install   /   Choose a drive");
        setup_note(L"   Attached drives   /   Read-only preview\r\n\r\n");
        for(UINTN i=page;i<count&&i<page+DRIVE_PAGE;i++){
            if(!drive_open(list[i],d))continue;
            setup_note(L"   [%d]  ",i-page+1);
            drive_label(d);
        }
        if(!count)setup_note(L"   No writable target drives found.\r\n");
        setup_note(L"\r\n   The source disk and unsupported media are excluded.\r\n"
              L"   Select by number. [r] Refresh  [esc] Cancel");
        index=drive_pick(&page,count,NULL,0);
    }while(index==DRIVE_REDRAW);
    if(index>=0)index=drive_open(list[index],d)?0:DRIVE_CANCEL;
    FreePool(list);
    return (int)index;
}
// A read-only type hint, never an authorization to write or resize.
// The plan engine validates the donor independently of these signatures.
static CHAR16 *drive_format(SetupDrive *d,const DiskPart *e,UINT8 *block){
    if(eq(e->type,dp_esp,16))return L"EFI System";
    unsigned n=(1082+d->bytes-1)/d->bytes;
    if(e->last-e->first+1<n||!drive_read(d,e->first,n,block))return L"Other";
    const UINT8 *id=block+3;
    if(eq(id,(const UINT8*)"-FVE-FS-",8))return L"BitLocker";
    if(eq(block,(const UINT8*)"LUKS\xba\xbe",6))return L"LUKS";
    if(u16le(block+510)==0xaa55){
        if(eq(id,(const UINT8*)"NTFS    ",8))return L"NTFS";
        if(eq(id,(const UINT8*)"EXFAT   ",8))return L"exFAT";
        if(eq(block+82,(const UINT8*)"FAT32   ",8))return L"FAT32";
        if(eq(block+54,(const UINT8*)"FAT16   ",8))return L"FAT16";
    }
    if(u16le(block+1024+56)==0xef53)
        return u32le(block+1024+96)&0x40?L"Linux ext4":L"Linux ext";
    return eq(e->type,dp_data,16)?L"Basic data":L"Other";
}
static int drive_space(SetupDrive *d,DiskPlan *p){
    unsigned parts=0,ids[DP_ENTRIES],rows=0;
    UINTN choices=0;
    for(unsigned i=0;i<DP_ENTRIES;i++)if(!dp_zero(p->before.part[i].type,16))ids[parts++]=i;
    for(;;){
        setup_title(L"Install   /   Partition layout");
        setup_note(L"   ");drive_label(d);
        if(p->blank)setup_note(L"   No disk label. A full blank check is required before GPT creation.\r\n");
        else setup_note(L"   GPT  %g\r\n",p->before.primary+56);
        setup_note(L"\r\n   Current partitions\r\n");
        for(unsigned i=rows;i<rows+DRIVE_PAGE&&i<parts;i++){
            const DiskPart *e=p->before.part+ids[i];
            setup_note(L"   %d    %s     %ld MiB    Start LBA %ld\r\n",ids[i]+1,
                       drive_format(d,e,p->scratch),(e->last-e->first+1)/disk_mib(d->bytes),e->first);
        }
        if(!parts)setup_note(L"   None\r\n");
        if(parts>DRIVE_PAGE)setup_note(L"   [t] More partitions\r\n");
        setup_note(L"\r\n");
        for(UINTN i=choices;i<p->slots&&i<choices+DRIVE_PAGE;i++){
            const DiskGap *g=&p->slot[i];
            setup_note(L"   [%d] ",i-choices+1);
            if(g->shrink)setup_note(L"Shrink FAT32 partition %d",g->shrink);
            else if(p->blank)setup_note(L"Create GPT on a blank disk");
            else setup_note(L"Free space at LBA %ld",g->first);
            setup_note(L"    up to %ld MiB\r\n",g->count/disk_mib(d->bytes));
        }
        if(!p->slots)setup_note(L"   No supported space. Free at least %d MiB using GParted or the\r\n"
                           L"   offline NTFS / ext4 helper on the ISO. Existing EFI stays intact.\r\n",disk_min(d->bytes)/disk_mib(d->bytes));
        setup_note(L"\r\n   Choose space by number. [r] Refresh drives  [esc] Cancel");
        INTN index=drive_pick(&choices,p->slots,&rows,parts);
        if(index!=DRIVE_REDRAW)return (int)index;
    }
}
static int drive_size(unsigned min,unsigned max,int resize){
    unsigned suggested=resize?max:max>20480?20480:max;
    for(;;){
        setup_title(resize?L"Resize   /   FAT32":L"Install   /   Allocate space");
        setup_note(L"   %s\r\n"
              L"   Available range  %d - %d MiB    Suggested  %d MiB\r\n"
              L"   [enter] Preview   [r] Refresh drives   [esc] Cancel\r\n\r\n"
              L"   Size in MiB (blank uses suggested) > ",resize?L"New partition size":L"NATIVEOS   /   FAT32 EFI + workspace",min,max,suggested);
        unsigned size=0,digits=0;
        for(;;){
            CHAR16 c=setup_key(0);
            if(c==27)return DRIVE_CANCEL;
            if(c=='R')return DRIVE_REFRESH;
            if(c=='\r')break;
            if(c=='\b'&&digits){size/=10;digits--;setup_note(L"\b \b");}
            if(c>='0'&&c<='9'&&digits<8){size=size*10+c-'0';digits++;setup_note(L"%c",c);}
        }
        if(!digits)return suggested;
        if(size>=min&&size<=max)return size;
        setup_note(L"\r\n   Outside the available range. Press a key to retry.");
        if(setup_key(0)==27)return DRIVE_CANCEL;
    }
}
static int drive_review(const SetupDrive *d,const DiskPlan *p){
    setup_title(L"Install   /   Review changes");
    setup_note(L"   ");drive_label(d);
    setup_note(L"   %s GPT   %g\r\n\r\n",p->blank?L"Create":L"Update",p->after.primary+56);
    if(d->identity.profile.ram)
        setup_note(L"   Boot files persist. The RAM workspace clears at shutdown.\r\n");
    if(p->resize){
        setup_note(L"   Shrink FAT32 partition %d   %ld -> %ld MiB\r\n"
              L"   Keep start LBA %ld   End LBA %ld -> %ld\r\n",
              p->resize,p->old_count/disk_mib(d->bytes),p->new_count/disk_mib(d->bytes),
              p->old_first,p->old_first+p->old_count-1,p->first-1);
    }
    setup_note(L"   Create EFI partition %d   %ld MiB   LBA %ld - %ld\r\n"
          L"   Format this partition as FAT32 and install NativeOS.\r\n"
          L"   Other partitions and boot entries will be kept.\r\n\r\n",
          p->part,p->count/disk_mib(d->bytes),p->first,p->first+p->count-1);
    ST->ConOut->SetAttribute(ST->ConOut,EFI_YELLOW);
    setup_note(L"   Back up important files and recovery keys before saving.\r\n"
          L"   Power loss can damage data. Esc cancels without saving.\r\n\r\n");
    ST->ConOut->SetAttribute(ST->ConOut,EFI_LIGHTGRAY);
    return setup_confirm(p->resize?L"RESIZE":L"INSTALL");
}
static const char *drive_manage(SetupDrive *d,DiskPlan *p,const DiskIO *io){
    unsigned ids[DP_ENTRIES],parts=0,unit=disk_mib(d->bytes);
    for(unsigned i=0;i<DP_ENTRIES;i++)if(!dp_zero(p->before.part[i].type,16))ids[parts++]=i;
    if(!parts)return "No partitions to edit.";
    UINTN page=0;
    for(;;){
        setup_title(L"Manage   /   Partitions");
        drive_label(d);
        for(unsigned i=page;i<parts&&i<page+DRIVE_PAGE;i++){
            const DiskPart *e=p->before.part+ids[i];
            setup_note(L"   [%d]  Partition %d   %s   %ld MiB   LBA %ld\r\n",i-page+1,ids[i]+1,
                       drive_format(d,e,p->scratch),(e->last-e->first+1)/unit,e->first);
        }
        setup_note(L"\r\n   Select a partition. [esc] Back");
        INTN selected=drive_pick(&page,parts,NULL,0);
        if(selected==DRIVE_REDRAW)continue;
        if(selected<0)return NULL;
        unsigned index=ids[selected];
        const DiskPart *e=p->before.part+index;
        uint64_t count=e->last-e->first+1,keep=0;
        setup_title(L"Manage   /   Partition actions");
        drive_label(d);
        setup_note(L"   Partition %d   %s   %ld MiB\r\n   %g\r\n",index+1,
                   drive_format(d,e,p->scratch),count/unit,e->guid);
        if(e->attributes)return "Protected partition. No changes made.";
        DiskFat fat;
        int resize=same_bytes(e->type,dp_data,16)&&dp_fat(p,io,e->first,count,&fat);
        unsigned min=resize?(dp_minimum(&fat,d->bytes)+unit-1)/unit:0;
        unsigned max=resize?dp_maximum(p,e,&fat)/unit:0;
        resize=resize&&min<=max&&(min!=max||count!=(uint64_t)max*unit);
        if(resize)setup_note(L"\r\n   [s] Resize FAT32 at the end\r\n");
        setup_note(L"   [d] Delete partition\r\n   [esc] Back\r\n");
        CHAR16 key=setup_key(0);
        if(key=='S'&&resize){
            int size=drive_size(min,max,1);
            if(size<0)continue;
            keep=(uint64_t)size*unit;
        }else if(key!='D')continue;
        const char *err=disk_edit(p,io,index,keep);
        if(err)return err;
        setup_title(keep?L"Review   /   Resize":L"Review   /   Delete");
        drive_label(d);
        setup_note(L"   Partition %d   %s   %ld MiB   LBA %ld - %ld\r\n   %g\r\n\r\n",
                   index+1,drive_format(d,e,p->scratch),count/unit,e->first,e->last,e->guid);
        if(keep)setup_note(L"   New size %ld MiB. New last LBA %ld. Start stays unchanged.\r\n",keep/unit,e->first+keep-1);
        else setup_note(L"   All files on this partition will become inaccessible.\r\n"
                        L"   Deleting a boot partition may prevent startup.\r\n");
        if(!setup_confirm(keep?L"RESIZE":L"DELETE"))return NULL;
        if(!drive_same(d))return "Drive changed. No writes.";
        d->saving=1;
        err=disk_apply(p,io);
        if(!err)setup_note(L"\r\n   Partition changes verified. Restart to refresh the disk layout.\r\n");
        return err;
    }
}
static int drive_install(EFI_LOADED_IMAGE *src,int manage){
    DiskPlan *p=setup_pages(sizeof *p);
    SetupDrive d={0};
    const char *err=p?NULL:"No memory for disk preview.";
    while(!err){
        int picked=choose_drive(&d);
        if(picked==DRIVE_CANCEL)break;
        if(picked==DRIVE_REFRESH)continue;
        DiskIO io={&d,d.blocks,drive_read,drive_write,drive_sync,d.bytes};
        err=disk_scan(p,&io);
        if(err)break;
        if(manage){err=drive_manage(&d,p,&io);break;}
        int slot=drive_space(&d,p);
        int size=slot<0?slot:drive_size(disk_min(d.bytes)/disk_mib(d.bytes),p->slot[slot].count/disk_mib(d.bytes),0);
        if(size==DRIVE_CANCEL)break;
        if(size==DRIVE_REFRESH)continue;
        UINT8 ids[32];
        if(!drive_ids(ids)){err="Cannot generate unique GPT IDs. No writes.";break;}
        if(p->blank){
            setup_note(L"\r\n   Checking every sector for data. Esc cancels.\r\n");
            d.progress=256*disk_mib(d.bytes);
        }
        err=disk_select(p,&io,slot,(uint64_t)size*disk_mib(d.bytes),ids,ids+16);
        d.progress=0;
        if(d.aborted){err=NULL;break;}
        if(err)break;
        if(!drive_review(&d,p))continue;
        setup_title(L"Install   /   Save");
        err=drive_save(src,&d,p,&io);
        break;
    }
    if(p)BS->FreePages((UINTN)p,EFI_SIZE_TO_PAGES(sizeof *p));
    if(err)setup_note(L"\r\n   %a\r\n",err);
    // Once saving started, firmware handles may describe the old partition
    // map. Even a failed write must take the restart path.
    if(err&&!d.saving)setup_pause();
    return d.saving;
}
