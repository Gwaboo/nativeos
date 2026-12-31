// One interactive transaction. Python keeps the selected disk locked and open.
// Both media hosts require 64-bit file offsets.
#include <unistd.h>
#include "../../boot/disk/plan.h"
_Static_assert(sizeof(off_t)>=8,"large file support required");

static DiskPlan p;
static DiskIO io;
static int fd;
static int load(void *ctx,uint64_t lba,unsigned n,uint8_t *out){
    (void)ctx;
    size_t len=n*io.bytes;
    return pread(fd,out,len,lba*io.bytes)==(ssize_t)len;
}
static int save(void *ctx,uint64_t lba,unsigned n,const uint8_t *in){
    (void)ctx;
    size_t len=n*io.bytes;
    return pwrite(fd,in,len,lba*io.bytes)==(ssize_t)len;
}
static int flush(void *ctx){(void)ctx;return !fsync(fd);}
const char *scan(int file,uint64_t bytes,unsigned sector){
    fd=file;
    io=(DiskIO){NULL,bytes/sector,load,save,flush,sector};
    return disk_scan(&p,&io);
}
int gap(unsigned i,uint64_t *row){
    if(i>=p.slots)return 0;
    row[0]=p.slot[i].first;row[1]=p.slot[i].count;row[2]=p.slot[i].shrink;
    return 1;
}
const char *select_gap(unsigned i,uint64_t sectors,const uint8_t *ids,uint64_t *row){
    const char *err=disk_select(&p,&io,i,sectors,ids,ids+16);
    if(!err){row[0]=p.first;row[1]=p.count;row[2]=p.part;}
    return err;
}
// Reserve the alignment gap for Limine without touching an existing MBR.
const char *boot_gap(const uint8_t *guid){
    if(p.phase!=DP_SELECTED||!p.blank||p.part!=1)return "Requires an empty disk.";
    if(!guid)return NULL;
    if(p.bytes!=512||p.first<2048)return "BIOS boot needs a 512-byte logical sector and a 1 MiB gap.";
    DiskPart *e=p.after.part+1;
    *e=(DiskPart){.first=dp_table(p.bytes)+2,.last=p.first-1,.name=u"BIOS boot"};
    __builtin_memcpy(e->type,"Hah!IdontNeedEFI",16);
    __builtin_memcpy(e->guid,guid,16);
    return dp_finish(&p);
}
const char *edit(unsigned part,uint64_t sectors){return disk_edit(&p,&io,part-1,sectors);}
const char *commit_plan(int undo){return undo?disk_restore(&p,&io):disk_apply(&p,&io);}
