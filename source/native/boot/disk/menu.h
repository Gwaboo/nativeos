#include "firmware.h"

static void drive_label(const SetupDrive *d){
    setup_identity(&d->identity);
    setup_note(L"   %ld MiB\r\n",d->blocks/2048);
    if(d->model[0]||d->serial[0])setup_note(L"   %a   %a\r\n",d->model,d->serial);
}
static int choose_drive(SetupDrive *d){
    UINTN n=0;EFI_HANDLE *list=NULL;
    if(EFI_ERROR(BS->LocateHandleBuffer(ByProtocol,&BlockIoProtocol,NULL,&n,&list)))return 0;
    UINTN count=0;
    for(UINTN i=0;i<n;i++)if(drive_open(list[i],NULL))list[count++]=list[i];
    int result=0;
    for(UINTN page=0;;){
        setup_title(L"Install   /   Choose a drive");
        setup_note(L"   Fixed drives   /   Read-only preview\r\n\r\n");
        for(UINTN i=page;i<count&&i<page+5;i++){
            if(!drive_open(list[i],d))continue;
            setup_note(L"   [%d]  ",i-page+1);
            drive_label(d);
        }
        if(!count)setup_note(L"   No compatible drives found. Check NVMe or direct SATA AHCI mode.\r\n");
        setup_note(L"\r\n   The source disk, removable media and non-512-byte drives are excluded.\r\n"
              L"   Select by number. [R] Refresh  [Esc] Cancel");
        if(count>5)setup_note(L"  [N/P] Page");
        setup_note(L"\r\n");
        CHAR16 c=setup_key(0);
        if(c=='R'){result=2;break;}
        if(c==27)break;
        if(c=='N'&&page+5<count)page+=5;
        if(c=='P'&&page>=5)page-=5;
        if(c>='1'&&c<='5'&&page+c-'1'<count){
            result=drive_open(list[page+c-'1'],d);
            break;
        }
    }
    FreePool(list);
    return result;
}
// A read-only type hint, never an authorization to write or resize.
// The plan engine validates the donor independently of these signatures.
static CHAR16 *drive_format(SetupDrive *d,const DiskPart *e){
    if(eq(e->type,dp_esp,16))return L"EFI System";
    UINT8 block[1536];
    if(e->last-e->first<2||!drive_read(d,e->first,3,block))return L"Other";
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
static int drive_space(SetupDrive *d,const DiskPlan *p){
    unsigned parts=0,ids[DP_ENTRIES],choices=0,rows=0;
    DiskPart e;
    for(unsigned i=1;i<=DP_ENTRIES;i++)if(disk_part(p,i,&e))ids[parts++]=i;
    for(;;){
        setup_title(L"Install   /   Partition layout");
        setup_note(L"   ");drive_label(d);
        if(p->blank)setup_note(L"   No disk label. A full blank check is required before GPT creation.\r\n");
        else setup_note(L"   GPT  %g\r\n",p->before.header[0]+56);
        setup_note(L"\r\n   Current partitions\r\n");
        for(unsigned i=rows;i<rows+5&&i<parts;i++){
            if(!disk_part(p,ids[i],&e))continue;
            CHAR16 *type=drive_format(d,&e);
            setup_note(L"   %d    %s     %ld MiB    Start LBA %ld\r\n",e.number,type,(e.last-e.first+1)/2048,e.first);
        }
        if(!parts)setup_note(L"   None\r\n");
        if(parts>5)setup_note(L"   [T] More partitions\r\n");
        setup_note(L"\r\n");
        for(unsigned i=choices;i<p->slots&&i<choices+5;i++){
            const DiskGap *g=&p->slot[i];
            setup_note(L"   [%d] ",i-choices+1);
            if(g->shrink)setup_note(L"Shrink FAT32 partition %d",g->shrink);
            else if(p->blank)setup_note(L"Create GPT on a blank disk");
            else setup_note(L"Free space at LBA %ld",g->first);
            setup_note(L"    up to %ld MiB\r\n",g->count/2048);
        }
        if(!p->slots)setup_note(L"   No supported space. Free at least 64 MiB using GParted or the\r\n"
                           L"   offline NTFS / ext4 helper on the ISO. Existing EFI stays intact.\r\n");
        setup_note(L"\r\n   Choose space by number. [R] Refresh drives  [Esc] Cancel");
        if(p->slots>5)setup_note(L"  [N/P] Page");
        setup_note(L"\r\n");
        CHAR16 c=setup_key(0);
        if(c==27)return -2;
        if(c=='R')return -1;
        if(c=='N'&&choices+5<p->slots)choices+=5;
        if(c=='P'&&choices>=5)choices-=5;
        if(c=='T')rows=rows+5<parts?rows+5:0;
        if(c>='1'&&c<='5'&&choices+c-'1'<p->slots)return (int)(choices+c-'1');
    }
}
static unsigned drive_size(const DiskGap *g){
    unsigned max=(unsigned)(g->count/2048);
    unsigned suggested=max>20480?20480:max;
    for(;;){
        setup_title(L"Install   /   Allocate space");
        setup_note(L"   NATIVEOS   /   FAT32 EFI + workspace\r\n"
              L"   Available range  64 - %d MiB    Suggested  %d MiB\r\n"
              L"   [Enter] Preview   [R] Refresh drives   [Esc] Cancel\r\n\r\n"
              L"   Size in MiB (blank uses suggested) > ",max,suggested);
        unsigned size=0,digits=0;
        for(;;){
            CHAR16 c=setup_key(0);
            if(c==27)return 0;
            if(c=='R')return UINT32_MAX;
            if(c=='\r')break;
            if(c=='\b'&&digits){size/=10;digits--;setup_note(L"\b \b");}
            if(c>='0'&&c<='9'&&digits<8){size=size*10+c-'0';digits++;setup_note(L"%c",c);}
        }
        if(!digits)return suggested;
        if(size>=64&&size<=max)return size;
        setup_note(L"\r\n   Outside the available range. Press a key to retry.");
        if(setup_key(0)==27)return 0;
    }
}
static int drive_review(const SetupDrive *d,const DiskPlan *p){
    setup_title(L"Install   /   Review changes");
    setup_note(L"   ");drive_label(d);
    setup_note(L"   %s GPT   %g\r\n\r\n",p->blank?L"Create":L"Update",p->after.header[0]+56);
    if(p->shrink){
        setup_note(L"   Shrink FAT32 partition %d   %ld -> %ld MiB\r\n"
              L"   Keep start LBA %ld   End LBA %ld -> %ld\r\n",
              p->shrink,p->old_count/2048,p->new_count/2048,
              p->old_first,p->old_first+p->old_count-1,p->first-1);
    }
    setup_note(L"   Create EFI partition %d   %ld MiB   LBA %ld - %ld\r\n"
          L"   Format this partition as FAT32 and install NativeOS.\r\n"
          L"   Other partitions and boot entries will be kept.\r\n\r\n",
          p->part,p->count/2048,p->first,p->first+p->count-1);
    ST->ConOut->SetAttribute(ST->ConOut,EFI_YELLOW);
    setup_note(L"   Back up important files and recovery keys before saving.\r\n"
          L"   Power loss can damage data. Esc cancels without saving.\r\n\r\n");
    ST->ConOut->SetAttribute(ST->ConOut,EFI_LIGHTGRAY);
    return setup_confirm(p->shrink?L"RESIZE":L"INSTALL");
}
static void drive_install(EFI_LOADED_IMAGE *src){
    DiskPlan *p=AllocatePool(sizeof *p);
    UINT8 *bytes=AllocatePool(65536+4095);
    SetupDrive d={.bounce=(UINT8*)(((UINTN)bytes+4095)&~(UINTN)4095)};
    const char *err=NULL;
    if(!p||!bytes)err="No memory for disk preview.";
    while(!err){
        int picked=choose_drive(&d);
        if(!picked)break;
        if(picked==2)continue;
        DiskIO io={&d,d.blocks,drive_read,drive_write,drive_sync};
        err=disk_scan(p,&io);
        if(err)break;
        int slot=drive_space(&d,p);
        if(slot==-2)break;
        if(slot<0)continue;
        unsigned size=drive_size(p->slot+slot);
        if(!size)break;
        if(size==UINT32_MAX)continue;
        UINT8 ids[32];
        if(!drive_ids(ids)){err="Cannot generate unique GPT IDs. No writes.";break;}
        if(p->blank){
            setup_note(L"\r\n   Checking every sector for data. Esc cancels.\r\n");
            d.progress=524288;
        }
        err=disk_select(p,&io,slot,(uint64_t)size*2048,ids,ids+16);
        d.progress=0;
        if(d.aborted){err=NULL;break;}
        if(err)break;
        if(!drive_review(&d,p))continue;
        setup_title(L"Install   /   Save");
        err=drive_save(src,&d,p,&io);
        break;
    }
    if(p)FreePool(p);
    if(bytes)FreePool(bytes);
    if(err)setup_note(L"\r\n   %a\r\n",err);
    if(d.saving){
        // Firmware partition handles can still describe the previous map.
        // Never offer a second write against those handles in this session.
        setup_restart=1;
    }else if(err){
        setup_note(L"   Press any key to return.\r\n");setup_key(0);
    }
}
