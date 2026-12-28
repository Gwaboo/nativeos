// Single CPU, one client, one file and one directory cursor. The only block
// device visible to FatFs is the bounded LABDATA slice.
#include <stdint.h>
#include <string.h>
#include "fatfs/ff.h"
#include "fatfs/diskio.h"
extern int lab_blocks(int,uint32_t,unsigned,uint8_t*);
DSTATUS disk_initialize(BYTE p){return p?STA_NOINIT:0;}
DSTATUS disk_status(BYTE p){return disk_initialize(p);}
DRESULT disk_ioctl(BYTE p,BYTE cmd,void *b){
    (void)b;
    return !p&&cmd==CTRL_SYNC?RES_OK:RES_PARERR; // synchronous FUA writes
}
DRESULT disk_read(BYTE p,BYTE *b,LBA_t s,UINT n){
    return !p&&lab_blocks(0,s,n,b)?RES_OK:RES_ERROR;
}
DRESULT disk_write(BYTE p,const BYTE *b,LBA_t s,UINT n){
    return !p&&lab_blocks(1,s,n,(BYTE*)b)?RES_OK:RES_ERROR;
}
// ASCII subset of the code page, including long names.
WCHAR ff_oem2uni(WCHAR c,WORD cp){(void)cp;return c<128?c:0;}
WCHAR ff_uni2oem(DWORD c,WORD cp){(void)cp;return c<128?c:0;}
DWORD ff_wtoupper(DWORD c){return c>='a'&&c<='z'?c-32:c;}
static FATFS fs;
static FIL file;
static DIR dir;
static unsigned ready,fh,dh,serial,access_mode;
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
    return ready;
}
int ws_ready(void){return ready;}
int ws_close(unsigned h){
    if(!h)return 4;
    if(h==dh){dh=0;return code(f_closedir(&dir));}
    if(h!=fh)return 4;
    fh=0;
    return code(f_close(&file));
}
void ws_end(void){
    if(fh)ws_close(fh);
    if(dh)ws_close(dh);
}
// Paths are built from validated components in files.rs. No other volume,
// drive letters, parent segments, or backslashes are accepted.
static int valid(const char *s){
    if(!ready||memcmp(s,"/workspace",10)||(s[10]&&s[10]!='/'))return 0;
    for(const char *p=s+10;*p;p++){
        if(*p==':'||*p=='\\'||(*p=='/'&&p[1]=='.'&&
           (!p[2]||p[2]=='/'||(p[2]=='.'&&(!p[3]||p[3]=='/')))))return 0;
    }
    return 1;
}
int ws_open(const char *s,unsigned flags,unsigned *out){
    if(!valid(s))return 3;
    if(flags==64){
        if(dh)return 4;
        int r=code(f_opendir(&dir,s));
        if(!r)*out=dh=next();
        return r;
    }
    if(fh||!s[10])return 4;
    if(!(flags&3)||flags&~63||((flags&60)&&!(flags&2))||
       ((flags&32)&&!(flags&8)))return 8;
    BYTE mode=flags&3;
    if(flags&32)mode|=FA_CREATE_NEW;
    else if(flags&8)mode|=(flags&16)?FA_CREATE_ALWAYS:FA_OPEN_ALWAYS;
    FRESULT r=f_open(&file,s,mode);
    if(r)return code(r);
    if((flags&16)&&!(flags&8)&&(r=f_truncate(&file))){f_close(&file);return code(r);}
    access_mode=flags;
    *out=fh=next();
    return 0;
}
int ws_io(unsigned h,int write,uint64_t pos,uint8_t *b,unsigned n,unsigned *done){
    *done=0;
    if(!h||h!=fh||!(access_mode&(write?2:1)))return 3;
    if(write&&(access_mode&4))pos=f_size(&file);
    if(!write && pos>=f_size(&file))return 1;
    // No sparse writes or exposure of uninitialized clusters.
    if(pos>f_size(&file)||n>UINT32_MAX-pos)return 4;
    if(pos!=f_tell(&file)&&f_lseek(&file,(DWORD)pos))return 4;
    if(!write)return code(f_read(&file,b,n,done));
    if(f_write(&file,b,n,done)||*done!=n)return 4;
    return 0;
}
static void attrs(FILINFO *f,unsigned *a){
    a[0]=f->fsize;
    a[1]=f->fattrib&AM_DIR?0040755:0100644;
}
int ws_stat(const char *s,unsigned h,unsigned *a){
    if(h){
        if(h==fh){a[0]=f_size(&file);a[1]=0100644;return 0;}
        if(h==dh){a[0]=0;a[1]=0040755;return 0;}
        return 4;
    }
    if(!s||!valid(s))return 3;
    FILINFO f;
    int r=code(f_stat(s,&f));
    if(!r)attrs(&f,a);
    return r;
}
int ws_next(unsigned h,char *name,unsigned *a){
    if(!h||dh!=h)return 4;
    FILINFO f;
    int r=code(f_readdir(&dir,&f));
    if(r)return r;
    if(!f.fname[0])return 1;
    attrs(&f,a);
    unsigned i=0;
    do{name[i]=f.fname[i];}while(f.fname[i++]&&i<256);
    return 0;
}
int ws_change(unsigned op,const char *s,const char *to){
    if(!valid(s)||!s[10])return 3;
    if(op==14)return code(f_mkdir(s));
    if(op==18)return valid(to)&&to[10]?code(f_rename(s,to)):3;
    FILINFO f;
    int r=code(f_stat(s,&f));
    if(r)return r;
    if((op==15&&!(f.fattrib&AM_DIR))||(op==13&&(f.fattrib&AM_DIR)))return 4;
    return op==13||op==15?code(f_unlink(s)):8;
}
void ws_disable(void){ready=0;}
