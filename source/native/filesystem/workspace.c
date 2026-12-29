// Each volume has one active filesystem call. Independent volumes may
// progress on other stacks. libntfs also owns one global allocator context.
#include <stdint.h>
#include <string.h>
#include "fatfs/ff.h"
#include "fatfs/diskio.h"
extern int lab_blocks(int,uint32_t,unsigned,uint8_t*);
extern int esp_blocks(int,uint32_t,unsigned,uint8_t*);
extern int usb_blocks(unsigned,uint32_t,unsigned,uint8_t*);
enum { USB_MOUNTS=FF_VOLUMES-2 };
static unsigned usb_present[USB_MOUNTS],usb_ready[USB_MOUNTS];
#include "usb_volume.h"
#include "ntfs/api.h"
void slice_fault(unsigned i){slice_fail(media+i);}
static const char *const usb_name[USB_MOUNTS]={
    "/usb","/usb2","/usb3","/usb4","/usb5","/usb6","/usb7","/usb8"
};
#ifdef NATIVE_PORTABLE
#include "../boot/disk/target.h"
static InstallSink *format_target;
static DRESULT format_io(int writing,BYTE *b,LBA_t s,UINT n){
    InstallSink *t=format_target;
    if(!n||s>=t->sectors||n>t->sectors-s)return RES_PARERR;
    return t->transfer(t->ctx,writing,s,n,b)?RES_OK:RES_ERROR;
}
#endif
DSTATUS disk_initialize(BYTE p){
    if(p>=2&&p<FF_VOLUMES)return usb_present[p-2]?(media[p-2].rw?0:STA_PROTECT):STA_NOINIT;
    return p>1?STA_NOINIT:0;
}
DSTATUS disk_status(BYTE p){return disk_initialize(p);}
DRESULT disk_ioctl(BYTE p,BYTE cmd,void *b){
#ifdef NATIVE_PORTABLE
    if(!p&&format_target){
        if(cmd==CTRL_SYNC)return format_target->sync(format_target->ctx)?RES_OK:RES_ERROR;
        if(cmd==GET_SECTOR_COUNT){*(LBA_t*)b=format_target->sectors;return RES_OK;}
        if(cmd==GET_BLOCK_SIZE){*(DWORD*)b=1;return RES_OK;}
        return RES_PARERR;
    }
#endif
    (void)b;
    if(p>=2&&p<FF_VOLUMES&&cmd==CTRL_SYNC)return slice_sync(p-2)?RES_OK:RES_ERROR;
    return p<=1&&cmd==CTRL_SYNC?RES_OK:RES_PARERR; // synchronous FUA writes
}
DRESULT disk_read(BYTE p,BYTE *b,LBA_t s,UINT n){
#ifdef NATIVE_PORTABLE
    if(!p&&format_target)return format_io(0,b,s,n);
#endif
    if(p>=2&&p<FF_VOLUMES)return slice_io(p-2,0,s,n,b)?RES_OK:RES_ERROR;
    return (p==0?lab_blocks(0,s,n,b):p==1?esp_blocks(0,s,n,b):0)?RES_OK:RES_ERROR;
}
DRESULT disk_write(BYTE p,const BYTE *b,LBA_t s,UINT n){
#ifdef NATIVE_PORTABLE
    if(!p&&format_target)return format_io(1,(BYTE*)b,s,n);
#endif
    if(p>=2){
        if(p>=FF_VOLUMES||!usb_writable(p-2)||media[p-2].nt)return RES_WRPRT;
        return slice_io(p-2,1,s,n,(BYTE*)b)?RES_OK:RES_ERROR;
    }
    return (p==0?lab_blocks(1,s,n,(BYTE*)b):p==1?esp_blocks(1,s,n,(BYTE*)b):0)?RES_OK:RES_ERROR;
}
// ASCII subset of the code page, including long names.
WCHAR ff_oem2uni(WCHAR c,WORD cp){(void)cp;return c<128?c:0;}
WCHAR ff_uni2oem(DWORD c,WORD cp){(void)cp;return c<128?c:0;}
DWORD ff_wtoupper(DWORD c){return c>='a'&&c<='z'?c-32:c;}
static FATFS fs,efi_fs,usb_fs[USB_MOUNTS];
static int readonly(unsigned p){return p>=2&&!usb_writable(p-2);}
static int is_nt(unsigned p){return p>=2&&media[p-2].nt;}
#include "ownership.h"
_Static_assert(FF_FS_LOCK>=4,"FatFs must lock both clients' file and directory handles");
typedef struct {
    FIL file;
    DIR dir;
    unsigned fh,dh,fp,dp,access_mode,rootdir,root_index;
} Client;
static Client desktop,remote;
static unsigned changes[FF_VOLUMES];
unsigned ws_revision(unsigned vol){return vol<FF_VOLUMES?changes[vol]:0;}
static unsigned ready,efi_ready,serial;
static int using_volume(const Client *u,unsigned p){
    return (u->fh&&u->fp==p)||(u->dh&&!u->rootdir&&u->dp==p);
}
static int volume_busy(unsigned p){
    return using_volume(&desktop,p)||using_volume(&remote,p);
}
static void invalidate(Client *u,unsigned p){
    if(u->fh&&u->fp==p)u->fh=0;
    if(u->dh&&!u->rootdir&&u->dp==p)u->dh=0;
}
#include "exfat_check.h"
static unsigned next(void){if(!++serial)serial++;return serial;}
static int code(FRESULT r){
    switch(r){
    case FR_OK:return 0;
    case FR_NO_FILE:case FR_NO_PATH:return 2;
    case FR_DENIED:case FR_INVALID_NAME:case FR_WRITE_PROTECTED:return 3;
    default:return 4;
    }
}
#ifdef NATIVE_PORTABLE
#include "install_fat.h"
extern int portable_live(void);
extern unsigned portable_seed(const uint8_t **);
#endif
int ws_mount(void){
    FILINFO f;
#ifdef NATIVE_PORTABLE
    // Only a dedicated, revalidated installation volume or the RAM disk
    // can reach this path. Never expose a second /efi alias.
    int live=portable_live();
    ready=efi_ready=0;
    if(f_mount(&fs,"",1)!=FR_OK||fs.volbase||
       fs.fs_type!=(live?FS_FAT16:FS_FAT32))return 0;
    if(live){
        if(f_mkdir("/workspace")!=FR_OK)return 0;
        const uint8_t *catalogue;
        unsigned n=portable_seed(&catalogue);
        if(n){
            FIL file;UINT done=0;
            if(f_open(&file,"/workspace/native.cat",FA_CREATE_NEW|FA_WRITE)!=FR_OK)return 0;
            FRESULT r=f_write(&file,catalogue,n,&done);
            if(f_close(&file)!=FR_OK||r!=FR_OK||done!=n)return 0;
        }
    }
    ready=f_stat("/workspace",&f)==FR_OK&&(f.fattrib&AM_DIR);
#else
    char label[16]={0};
    ready=f_mount(&fs,"",1)==FR_OK && fs.fs_type==FS_FAT32 && !fs.volbase &&
        fs.csize==32 && f_getlabel("",label,0)==FR_OK &&
        !memcmp(label,"LABDATA",8) && f_stat("/workspace",&f)==FR_OK && (f.fattrib&AM_DIR);
    efi_ready=f_mount(&efi_fs,"1:",1)==FR_OK && efi_fs.fs_type==FS_FAT32 &&
        !efi_fs.volbase && f_stat("1:/EFI/OptiPlexLab/Native.efi",&f)==FR_OK;
#endif
    if(ready)space_prime(0);
    if(efi_ready)space_prime(1);
    return ready;
}
// Called only outside FatFs operations. Invalidate handles before a new
// stick can reuse that path. Other mounted filesystems remain available.
void ws_usb_remove(unsigned i){
    if(i>=USB_MOUNTS)return;
    VOLUME_HOLD(i+2);
    mount_generation[i+2]++;
    snapshot[i+2]=(SpaceSnapshot){0};
    if(usb_present[i])changes[i+2]++;
    if(auditing(i+2))audit->removed=1;
    invalidate(&desktop,i+2);
    invalidate(&remote,i+2);
    usb_present[i]=usb_ready[i]=0;
    char drive[]={'2'+i,':',0};
    if(media[i].nt)nt_unmount(i);
    else f_mount(NULL,drive,0);
    media[i]=(Slice){0};
}
int ws_usb_mount(unsigned i){
    if(i>=USB_MOUNTS)return 0;
    VOLUME_HOLD(i+2);
    ws_usb_remove(i);
    char drive[]={'2'+i,':',0};
    usb_present[i]=1;
    if(slice_find(i)){
#ifdef NATIVE_PORTABLE
        if(portable_live())media[i].rw=0;
#endif
        if(media[i].nt){
            HOLD_MUTEX(allocator,&nt_context);
            usb_ready[i]=nt_mount(i,media[i].count,&media[i].rw);
        }
        else usb_ready[i]=f_mount(usb_fs+i,drive,1)==FR_OK&&!usb_fs[i].volbase;
    }
    if(!usb_ready[i])ws_usb_remove(i);
    else space_prime(i+2);
    return usb_ready[i];
}
int ws_usb_eject(unsigned i){
    if(i>=USB_MOUNTS)return 0;
    VOLUME_LIVE(i+2,0);
    if(!usb_ready[i]||volume_busy(i+2)||auditing(i+2))return 0;
    if(!slice_sync(i))return 0;
    if(media[i].nt){
        int ok=nt_unmount(i);
        media[i].nt=0;
        if(!ok||!slice_sync(i)){usb_ready[i]=0;return 0;}
    }
    ws_usb_remove(i);
    return 1;
}
int ws_ready(void){return ready;}
// Local callers check their own slots. Shutdown must check both.
int ws_idle(void){return !desktop.fh&&!desktop.dh;}
int ws_all_idle(void){
    for(unsigned i=0;i<FF_VOLUMES;i++)if(volume_gate[i].holder)return 0;
    return ws_idle()&&!remote.fh&&!remote.dh&&!audit;
}
static int close_handle(Client *u,unsigned h){
    if(!h)return 4;
    unsigned volume=h==u->dh?u->dp:u->fp;
    if(h==u->dh&&u->rootdir){u->dh=u->rootdir=0;return 0;}
    if(h!=u->dh&&h!=u->fh)return 4;
    VOLUME_LIVE(volume,4);
    if(h==u->dh){
        u->dh=0;
        return is_nt(u->dp)?nt_close(u->dp-2,1):code(f_closedir(&u->dir));
    }
    if(h!=u->fh)return 4;
    u->fh=0;
    unsigned p=u->fp;
    if(u->access_mode&2)changes[p]++;
    if(is_nt(p))return nt_close(p-2,0);
    int r=code(f_close(&u->file));
    if(p>=2&&(!slice_sync(p-2)||r))return 4;
    return r;
}
int ws_close(unsigned h){return close_handle(&desktop,h);}
int ws_remote_close(unsigned h){return close_handle(&remote,h);}
static void end_handles(Client *u){
    if(u->fh)close_handle(u,u->fh);
    if(u->dh)close_handle(u,u->dh);
}
int ws_remote_active(void){return remote.fh||remote.dh||audit;}
void ws_remote_end(void){ws_audit_cancel();end_handles(&remote);}
void ws_end(void){end_handles(&desktop);ws_remote_end();}
// Resolve only /workspace, /efi and /usb. Never interpret client drive prefixes.
static int resolve(const char *s,char *dst){
    if(!s||s[0]!='/')return 0;
    unsigned n=0;
    while(s[n]&&n<512)n++;
    if(n>=512)return 0;
    for(unsigned i=0;i<n;i++){
        unsigned c=(unsigned char)s[i];
        if(c<32||c>126||c==':'||c=='\\')return 0;
        if(c=='/'&&s[i+1]=='.'&&(!s[i+2]||s[i+2]=='/'||
           (s[i+2]=='.'&&(!s[i+3]||s[i+3]=='/'))))return 0;
    }
    const char *tail;
    if(n>=10&&!memcmp(s,"/workspace",10)&&(!s[10]||s[10]=='/')){
        if(!ready)return 0;
        dst[0]='0';dst[1]=':';tail=s;
    }else if(n>=4&&!memcmp(s,"/efi",4)&&(!s[4]||s[4]=='/')){
        if(!efi_ready)return 0;
        dst[0]='1';dst[1]=':';tail=s+4;
    }else{
        unsigned i=0;
        for(;i<USB_MOUNTS;i++){
            unsigned k=i?5:4;
            if(usb_ready[i]&&n>=k&&!memcmp(s,usb_name[i],k)&&(!s[k]||s[k]=='/')){
                dst[0]='2'+i;dst[1]=':';tail=s+k;break;
            }
        }
        if(i==USB_MOUNTS)return 0;
    }
    unsigned i=2;
    if(!*tail)dst[i++]='/';
    while(*tail)dst[i++]=*tail++;
    dst[i]=0;
    return 1;
}
static int mount_root(const char *s){
    for(unsigned i=0;i<USB_MOUNTS;i++)if(!strcmp(s,usb_name[i]))return 1;
    return !strcmp(s,"/")||!strcmp(s,"/workspace")||!strcmp(s,"/efi");
}
static int open_handle(Client *u,const char *s,unsigned flags,unsigned *out){
    char path[520];
    if(!strcmp(s,"/")){
        if(flags!=64||u->dh)return 3;
        u->rootdir=1;u->root_index=0;*out=u->dh=next();return 0;
    }
    if(!resolve(s,path))return 3;
    unsigned p=path[0]-'0';
    VOLUME_LIVE(p,4);
    if(readonly(p)&&flags!=64&&flags!=1)return 3;
    if(auditing(p))return 4;
    // libntfs keeps one file and directory cursor per volume. FatFs
    // provides its own object locks including aliases and case variants.
    if(is_nt(p)&&using_volume(u==&desktop?&remote:&desktop,p))return 4;
    if(flags==64){
        if(u->dh)return 4;
        u->dp=p;
        int r=is_nt(u->dp)?nt_open(p-2,path+2,flags):code(f_opendir(&u->dir,path));
        if(!r)*out=u->dh=next();
        return r;
    }
    if(u->fh||mount_root(s))return 4;
    if(!(flags&3)||flags&~63||((flags&60)&&!(flags&2))||
       ((flags&32)&&!(flags&8)))return 8;
    u->fp=p;
    if(is_nt(p)){
        int r=nt_open(p-2,path+2,flags);
        if(!r){u->access_mode=flags;*out=u->fh=next();}
        return r;
    }
    BYTE mode=flags&3;
    if(flags&32)mode|=FA_CREATE_NEW;
    else if(flags&8)mode|=(flags&16)?FA_CREATE_ALWAYS:FA_OPEN_ALWAYS;
    FRESULT r=f_open(&u->file,path,mode);
    if(r)return code(r);
    if((flags&16)&&!(flags&8)&&(r=f_truncate(&u->file))){f_close(&u->file);return code(r);}
    u->access_mode=flags;
    *out=u->fh=next();
    return 0;
}
// Keep the final document check, staging and rename in one transaction.
void ws_save_begin(void){FS_LOCK(volume_gate);}
void ws_save_end(void){FS_UNLOCK(volume_gate);}
int ws_open(const char *s,unsigned flags,unsigned *out){return open_handle(&desktop,s,flags,out);}
int ws_remote_open(const char *s,unsigned flags,unsigned *out){return open_handle(&remote,s,flags,out);}
// An open read-only FAT32 file has a stable chain under FF_FS_LOCK.
// Give each reader its own FAT sector window when the volume is clean.
// Only seek/read use the private view. Close and metadata still use the
// mounted volume. A nested Notepad commit keeps its outer lock.
_Static_assert(!FF_FS_TINY&&FF_FS_LOCK>=5,"independent read windows require file locks");
static int file_bytes(Client *u,int write,uint64_t pos,uint8_t *b,unsigned n,unsigned part,unsigned *done){
    if(write&&(u->access_mode&4))pos=f_size(&u->file);
    if(!write && pos>=f_size(&u->file))return 1;
    // No sparse writes or exposure of uninitialized clusters.
    if(pos>f_size(&u->file)||n>UINT64_MAX-pos||(write&&u->file.obj.fs->fs_type!=FS_EXFAT&&(pos>UINT32_MAX||n>UINT32_MAX-pos)))return 4;
    if(pos!=f_tell(&u->file)){
        uint64_t target=pos;
        if(u==&remote){
            // FatFs follows links from the current cluster on a forward seek,
            // or the first cluster after a rewind. End partial seeks at a
            // cluster boundary to avoid loading an unneeded data sector.
            uint64_t size=(uint64_t)u->file.obj.fs->csize*512,cur=f_tell(&u->file);
            uint64_t start=cur&&cur<pos?(cur-1)&~(size-1):0;
            if(pos-start>size*128)target=start+size*128;
        }
        if(f_lseek(&u->file,(FSIZE_t)target)||f_tell(&u->file)!=target)return 4;
        if(target!=pos)return 9; // Internal continuation, zero bytes transferred.
    }
    if(!write)return code(f_read(&u->file,b,part,done));
    if(f_write(&u->file,b,part,done)||*done!=part)return 4;
    return 0;
}
// Check the entire remaining range before issuing a partial operation.
// In particular, never write the prefix of a FAT32 request crossing 4 GiB.
static int transfer(Client *u,unsigned h,int write,uint64_t pos,uint8_t *b,unsigned n,unsigned *done){
    *done=0;
    if(!h||h!=u->fh||!(u->access_mode&(write?2:1)))return 3;
    VOLUME_LIVE(u->fp,4);
    if(h!=u->fh)return 4;
    if(write&&readonly(u->fp))return 3;
    unsigned part=u==&remote&&n>32768?32768:n;
    if(is_nt(u->fp))return nt_io(u->fp-2,write,pos,b,n,part,done);
    if(u->fp!=0||u->access_mode!=1||fs.wflag)
        return file_bytes(u,write,pos,b,n,part,done);
    FATFS view;
    memcpy(&view,&fs,offsetof(FATFS,win));
    view.winsect=(LBA_t)-1;
    view.lfnbuf=NULL;view.dirbuf=NULL;
    u->file.obj.fs=&view;
    drop_mutex(&window);
    window=NULL;
    int result=file_bytes(u,0,pos,b,n,part,done);
    u->file.obj.fs=&fs;
    return result;
}
// Use a dedicated file handle. The firmware read can share the two NVMe
// read groups with another open file and never displaces a user cursor.
int ws_read_firmware(unsigned char *dst,unsigned len){
    if(!ready)return 2;
    Client reader={0};
    unsigned h=0,n=0;
    int r=open_handle(&reader,"/workspace/firmware/iwlwifi-8265-36.ucode",1,&h);
    if(r)return r;
    int ok=f_size(&reader.file)==len&&
           !transfer(&reader,h,0,0,dst,len,&n)&&n==len;
    return !close_handle(&reader,h)&&ok?0:1;
}
int ws_io(unsigned h,int write,uint64_t pos,uint8_t *b,unsigned n,unsigned *done){
    return transfer(&desktop,h,write,pos,b,n,done);
}
int ws_remote_io(unsigned h,int write,uint64_t pos,uint8_t *b,unsigned n,unsigned *done){
    return transfer(&remote,h,write,pos,b,n,done);
}
static void attrs(FILINFO *f,unsigned *a){
    a[0]=(unsigned)f->fsize;a[2]=(unsigned)(f->fsize>>32);
    a[1]=f->fattrib&AM_DIR?0040755:0100644;
    if(f->fattrib&AM_RDO)a[1]&=~0222u;
}
static int stat_handle(Client *u,const char *s,unsigned h,unsigned *a){
    a[2]=0;
    if(h){
        if(h==u->dh&&u->rootdir){a[0]=0;a[1]=0040755;return 0;}
        if(h!=u->fh&&h!=u->dh)return 4;
        VOLUME_LIVE(h==u->fh?u->fp:u->dp,4);
        if(h==u->fh&&is_nt(u->fp)){
            int r=nt_stat(u->fp-2,NULL,a);
            if(!r&&readonly(u->fp))a[1]&=~0222u;
            return r;
        }
        if(h==u->fh){a[0]=(unsigned)f_size(&u->file);a[2]=(unsigned)(f_size(&u->file)>>32);a[1]=readonly(u->fp)?0100444:0100644;return 0;}
        if(h==u->dh){a[0]=0;a[1]=!u->rootdir&&readonly(u->dp)?0040555:0040755;return 0;}
        return 4;
    }
    if(!s)return 3;
    for(unsigned i=0;i<USB_MOUNTS;i++)if(!strcmp(s,usb_name[i])){
        a[0]=0;a[1]=usb_writable(i)?0040755:0040555;return usb_ready[i]?0:2;
    }
    if(mount_root(s)){
        if((!strcmp(s,"/workspace")&&!ready)||(!strcmp(s,"/efi")&&!efi_ready))return 4;
        a[0]=0;a[1]=0040755;return 0;
    }
    char path[520];
    if(!resolve(s,path))return 3;
    FILINFO f;
    unsigned p=path[0]-'0';
    VOLUME_LIVE(p,4);
    int r=is_nt(p)?nt_stat(p-2,path+2,a):code(f_stat(path,&f));
    if(!r){if(!is_nt(p))attrs(&f,a);if(readonly(p))a[1]&=~0222u;}
    return r;
}
int ws_stat(const char *s,unsigned h,unsigned *a){return stat_handle(&desktop,s,h,a);}
int ws_remote_stat(const char *s,unsigned h,unsigned *a){return stat_handle(&remote,s,h,a);}
static int list_next(Client *u,unsigned h,char *name,unsigned *a){
    a[2]=0;
    if(!h||u->dh!=h)return 4;
    if(u->rootdir){
        while(u->root_index<FF_VOLUMES){
            unsigned i=u->root_index++;
            if(i>=2){
                if(!usb_ready[i-2])continue;
                strcpy(name,usb_name[i-2]+1);a[0]=0;a[1]=readonly(i)?0040555:0040755;return 0;
            }
            if(i?!efi_ready:!ready)continue;
            strcpy(name,i?"efi":"workspace");a[0]=0;a[1]=0040755;return 0;
        }
        return 1;
    }
    VOLUME_LIVE(u->dp,4);
    if(h!=u->dh)return 4;
    FILINFO f;
    if(is_nt(u->dp)){
        int r=nt_next(u->dp-2,name,a);
        if(!r&&readonly(u->dp))a[1]&=~0222u;
        return r;
    }
    int r=code(f_readdir(&u->dir,&f));
    if(r)return r;
    if(!f.fname[0])return 1;
    attrs(&f,a);
    if(readonly(u->dp))a[1]&=~0222u;
    unsigned i=0;
    do{name[i]=f.fname[i];}while(f.fname[i++]&&i<256);
    return 0;
}
extern void directory_turn(void);
int ws_next(unsigned h,char *name,unsigned *a){
    static unsigned steps;
    int rc;
    do{
        rc=list_next(&desktop,h,name,a);
        if(rc&&rc!=9)return rc;
        if(!(++steps&7)){
            directory_turn();
            if(h!=desktop.dh)return 4;
        }
    }while(rc==9);
    return 0;
}
int ws_remote_next(unsigned h,char *name,unsigned *a){return list_next(&remote,h,name,a);}
// A page bookmark contains offsets only. Reopen for permissions and a fresh
// lock on every page. Never restore across a mount, directory or content change.
typedef struct {
    unsigned page,vol,revision;
    union {
        struct {DWORD first,offset,cluster;LBA_t sector;WORD mount;} fat;
        NtCursor nt;
    };
} PageMark;
int ws_page(unsigned h,unsigned page,int save){
    static PageMark pages[8];
    if(!page||!h||h!=desktop.dh||desktop.rootdir)return 0;
    unsigned p=desktop.dp;
    VOLUME_LIVE(p,0);
    if(h!=desktop.dh)return 0;
    if((remote.fh&&remote.fp==p&&(remote.access_mode&2))||
       (desktop.fh&&desktop.fp==p&&(desktop.access_mode&2)))return 0;
    PageMark *m=pages+(page%8);
    if(!save&&(m->page!=page||m->vol!=p||m->revision!=changes[p]))return 0;
    if(is_nt(p)){
        if(!nt_cursor(p-2,&m->nt,save))return 0;
    }else{
        DIR *d=&desktop.dir;
        if(save){
            if(!d->sect)return 0;
            m->fat.first=d->obj.sclust;m->fat.mount=d->obj.id;
            m->fat.offset=d->dptr;m->fat.cluster=d->clust;m->fat.sector=d->sect;
        }else{
            if(m->fat.first!=d->obj.sclust||m->fat.mount!=d->obj.id)return 0;
            d->dptr=m->fat.offset;d->clust=m->fat.cluster;d->sect=m->fat.sector;
            d->dir=d->obj.fs->win+d->dptr%FF_MAX_SS;
        }
    }
    if(save){m->page=page;m->vol=p;m->revision=changes[p];}
    return 1;
}
int ws_change(unsigned op,const char *s,const char *to){
    char path[520],dest[520];
    if(!resolve(s,path)||mount_root(s))return 3;
    unsigned p=path[0]-'0';
    VOLUME_LIVE(p,4);
    if(readonly(p))return 3;
    if(auditing(p)||(is_nt(p)&&volume_busy(p)))return 4;
    if(op==18&&(!to||!resolve(to,dest)||mount_root(to)||dest[0]!=path[0]))return 3;
    changes[p]++;
    if(is_nt(p))return nt_change(p-2,op,path+2,op==18?dest+2:NULL);
    if(op==14)return code(f_mkdir(path));
    if(op==18)return code(f_rename(path,dest));
    FILINFO f;
    int r=code(f_stat(path,&f));
    if(r)return r;
    if((op==15&&!(f.fattrib&AM_DIR))||(op==13&&(f.fattrib&AM_DIR)))return 4;
    return op==13||op==15?code(f_unlink(path)):8;
}
void ws_disable(void){ready=efi_ready=0;}

// Telemetry never goes to disk or borrows a live filesystem window.
int volume_space(unsigned index,uint64_t *total,uint64_t *available){
    if(index>=FF_VOLUMES||!(index>=2?usb_ready[index-2]:index?efi_ready:ready))return 0;
    SpaceSnapshot *s=snapshot+index;
    if(!volume_gate[index].holder)space_refresh(index);
    if(!s->total)return 0;
    *total=s->total;*available=s->free;
    return 1;
}

unsigned usb_volume_type(unsigned i){
    return i<USB_MOUNTS&&usb_ready[i]?(media[i].nt?5:usb_fs[i].fs_type):0;
}
