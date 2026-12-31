// One interactive transaction. Python keeps the selected disk locked and open.
// Use only the Linux x86-64 libc ABI shared by the build host and musl.
#include <unistd.h>
#include "../../boot/disk/plan.h"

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
const char *edit(unsigned part,uint64_t sectors){return disk_edit(&p,&io,part-1,sectors);}
const char *commit_plan(int undo){return undo?disk_restore(&p,&io):disk_apply(&p,&io);}
