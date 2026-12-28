// Single CPU and one client. Virtual mounts expose two authorized FAT32 slices and bounded USB data volumes.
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
DSTATUS disk_initialize(BYTE p){
    if(p>=2&&p<FF_VOLUMES)return usb_present[p-2]?(media[p-2].rw?0:STA_PROTECT):STA_NOINIT;
    return p>1?STA_NOINIT:0;
}
DSTATUS disk_status(BYTE p){return disk_initialize(p);}
DRESULT disk_ioctl(BYTE p,BYTE cmd,void *b){
    (void)b;
    if(p>=2&&p<FF_VOLUMES&&cmd==CTRL_SYNC)return slice_sync(p-2)?RES_OK:RES_ERROR;
    return p<=1&&cmd==CTRL_SYNC?RES_OK:RES_PARERR; // synchronous FUA writes
}
DRESULT disk_read(BYTE p,BYTE *b,LBA_t s,UINT n){
    if(p>=2&&p<FF_VOLUMES)return slice_io(p-2,0,s,n,b)?RES_OK:RES_ERROR;
    return (p==0?lab_blocks(0,s,n,b):p==1?esp_blocks(0,s,n,b):0)?RES_OK:RES_ERROR;
}
DRESULT disk_write(BYTE p,const BYTE *b,LBA_t s,UINT n){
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
static unsigned fp,dp; // Logical volume of each open handle
static int readonly(unsigned p){return p>=2&&!usb_writable(p-2);}
static int is_nt(unsigned p){return p>=2&&media[p-2].nt;}
static FIL file;
static DIR dir;
// The same handle API serves local windows, console writes and SFTP.
static unsigned changes[FF_VOLUMES];
unsigned ws_revision(unsigned vol){return vol<FF_VOLUMES?changes[vol]:0;}
static unsigned ready,efi_ready,fh,dh,serial,access_mode,rootdir,root_index;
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
int ws_mount(void){
    FILINFO f;
    char label[16]={0};
    ready=f_mount(&fs,"",1)==FR_OK && fs.fs_type==FS_FAT32 && !fs.volbase &&
        fs.csize==32 && f_getlabel("",label,0)==FR_OK &&
        !memcmp(label,"LABDATA",8) && f_stat("/workspace",&f)==FR_OK && (f.fattrib&AM_DIR);
    efi_ready=f_mount(&efi_fs,"1:",1)==FR_OK && efi_fs.fs_type==FS_FAT32 &&
        !efi_fs.volbase && f_stat("1:/EFI/OptiPlexLab/Native.efi",&f)==FR_OK;
    return ready;
}
// Called only outside FatFs operations. Invalidate handles before a new
// stick can reuse that path. Other mounted filesystems remain available.
void ws_usb_remove(unsigned i){
    if(i>=USB_MOUNTS)return;
    if(fh&&fp==i+2)fh=0;
    if(dh&&!rootdir&&dp==i+2)dh=0;
    usb_present[i]=usb_ready[i]=0;
    char drive[]={'2'+i,':',0};
    if(media[i].nt)nt_unmount(i);
    else f_mount(NULL,drive,0);
    media[i]=(Slice){0};
}
int ws_usb_mount(unsigned i){
    if(i>=USB_MOUNTS)return 0;
    ws_usb_remove(i);
    char drive[]={'2'+i,':',0};
    usb_present[i]=1;
    if(slice_find(i)){
        if(media[i].nt)usb_ready[i]=nt_mount(i,media[i].count,&media[i].rw);
        else usb_ready[i]=f_mount(usb_fs+i,drive,1)==FR_OK&&!usb_fs[i].volbase;
    }
    if(!usb_ready[i])ws_usb_remove(i);
    return usb_ready[i];
}
int ws_usb_eject(unsigned i){
    if(i>=USB_MOUNTS||!usb_ready[i]||(fh&&fp==i+2)||(dh&&!rootdir&&dp==i+2))return 0;
    if(!slice_sync(i))return 0;
    if(media[i].nt){
        int ok=nt_unmount(i);
        media[i].nt=0;
        if(!ok||!slice_sync(i)){usb_ready[i]=0;return 0;}
    }
    ws_usb_remove(i);
    return 1;
}
int ws_idle(void){return !fh&&!dh;}
int ws_ready(void){return ready;}
int ws_efi_ready(void){return efi_ready;}
int ws_close(unsigned h){
    if(!h)return 4;
    if(h==dh){dh=0;if(rootdir){rootdir=0;return 0;}return is_nt(dp)?nt_close(dp-2,1):code(f_closedir(&dir));}
    if(h!=fh)return 4;
    fh=0;
    if(access_mode&2)changes[fp]++;
    if(is_nt(fp))return nt_close(fp-2,0);
    int r=code(f_close(&file));
    if(fp>=2&&(!slice_sync(fp-2)||r))return 4;
    return r;
}
void ws_end(void){
    if(fh)ws_close(fh);
    if(dh)ws_close(dh);
}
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
int ws_open(const char *s,unsigned flags,unsigned *out){
    char path[520];
    if(!strcmp(s,"/")){
        if(flags!=64||dh)return 3;
        rootdir=1;root_index=0;*out=dh=next();return 0;
    }
    if(!resolve(s,path))return 3;
    unsigned p=path[0]-'0';
    if(readonly(p)&&flags!=64&&flags!=1)return 3;
    if(flags==64){
        if(dh)return 4;
        dp=p;
        int r=is_nt(dp)?nt_open(p-2,path+2,flags):code(f_opendir(&dir,path));
        if(!r)*out=dh=next();
        return r;
    }
    if(fh||mount_root(s))return 4;
    if(!(flags&3)||flags&~63||((flags&60)&&!(flags&2))||
       ((flags&32)&&!(flags&8)))return 8;
    fp=p;
    if(is_nt(p)){
        int r=nt_open(p-2,path+2,flags);
        if(!r){access_mode=flags;*out=fh=next();}
        return r;
    }
    BYTE mode=flags&3;
    if(flags&32)mode|=FA_CREATE_NEW;
    else if(flags&8)mode|=(flags&16)?FA_CREATE_ALWAYS:FA_OPEN_ALWAYS;
    FRESULT r=f_open(&file,path,mode);
    if(r)return code(r);
    if((flags&16)&&!(flags&8)&&(r=f_truncate(&file))){f_close(&file);return code(r);}
    access_mode=flags;
    *out=fh=next();
    return 0;
}
int ws_io(unsigned h,int write,uint64_t pos,uint8_t *b,unsigned n,unsigned *done){
    *done=0;
    if(!h||h!=fh||!(access_mode&(write?2:1)))return 3;
    if(write&&readonly(fp))return 3;
    if(is_nt(fp))return nt_io(fp-2,write,pos,b,n,done);
    if(write&&(access_mode&4))pos=f_size(&file);
    if(!write && pos>=f_size(&file))return 1;
    // No sparse writes or exposure of uninitialized clusters.
    if(pos>f_size(&file)||n>UINT64_MAX-pos||(write&&file.obj.fs->fs_type!=FS_EXFAT&&(pos>UINT32_MAX||n>UINT32_MAX-pos)))return 4;
    if(pos!=f_tell(&file)&&f_lseek(&file,(FSIZE_t)pos))return 4;
    if(!write)return code(f_read(&file,b,n,done));
    if(f_write(&file,b,n,done)||*done!=n)return 4;
    return 0;
}
static void attrs(FILINFO *f,unsigned *a){
    a[0]=(unsigned)f->fsize;a[2]=(unsigned)(f->fsize>>32);
    a[1]=f->fattrib&AM_DIR?0040755:0100644;
    if(f->fattrib&AM_RDO)a[1]&=~0222u;
}
int ws_stat(const char *s,unsigned h,unsigned *a){
    a[2]=0;
    if(h){
        if(h==fh&&is_nt(fp)){
            int r=nt_stat(fp-2,NULL,a);
            if(!r&&readonly(fp))a[1]&=~0222u;
            return r;
        }
        if(h==fh){a[0]=(unsigned)f_size(&file);a[2]=(unsigned)(f_size(&file)>>32);a[1]=readonly(fp)?0100444:0100644;return 0;}
        if(h==dh){a[0]=0;a[1]=!rootdir&&readonly(dp)?0040555:0040755;return 0;}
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
    int r=is_nt(p)?nt_stat(p-2,path+2,a):code(f_stat(path,&f));
    if(!r){if(!is_nt(p))attrs(&f,a);if(readonly(p))a[1]&=~0222u;}
    return r;
}
int ws_next(unsigned h,char *name,unsigned *a){
    a[2]=0;
    if(!h||dh!=h)return 4;
    if(rootdir){
        while(root_index<FF_VOLUMES){
            unsigned i=root_index++;
            if(i>=2){
                if(!usb_ready[i-2])continue;
                strcpy(name,usb_name[i-2]+1);a[0]=0;a[1]=readonly(i)?0040555:0040755;return 0;
            }
            if(i?!efi_ready:!ready)continue;
            strcpy(name,i?"efi":"workspace");a[0]=0;a[1]=0040755;return 0;
        }
        return 1;
    }
    FILINFO f;
    if(is_nt(dp)){
        int r=nt_next(dp-2,name,a);
        if(!r&&readonly(dp))a[1]&=~0222u;
        return r;
    }
    int r=code(f_readdir(&dir,&f));
    if(r)return r;
    if(!f.fname[0])return 1;
    attrs(&f,a);
    if(readonly(dp))a[1]&=~0222u;
    unsigned i=0;
    do{name[i]=f.fname[i];}while(f.fname[i++]&&i<256);
    return 0;
}
int ws_change(unsigned op,const char *s,const char *to){
    char path[520],dest[520];
    if(!resolve(s,path)||mount_root(s))return 3;
    unsigned p=path[0]-'0';
    if(readonly(p))return 3;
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

// Return usable FAT32 bytes, excluding filesystem overhead. FatFs tracks
// allocation changes in memory after the first successful free-space query.
int volume_space(unsigned index,uint64_t *total,uint64_t *available){
    FATFS *vol;
    DWORD count;
    if(index>=FF_VOLUMES||!(index>=2?usb_ready[index-2]:index?efi_ready:ready))return 0;
    if(is_nt(index))return nt_space(index-2,total,available);
    char drive[]={'0'+index,':',0};
    if(f_getfree(drive,&count,&vol)!=FR_OK||!vol||
       vol->n_fatent<2||count>vol->n_fatent-2)return 0;
    *total=(uint64_t)(vol->n_fatent-2)*vol->csize*512;
    *available=(uint64_t)count*vol->csize*512;
    return 1;
}

unsigned usb_volume_type(unsigned i){
    return i<USB_MOUNTS&&usb_ready[i]?(media[i].nt?5:usb_fs[i].fs_type):0;
}
