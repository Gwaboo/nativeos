// 512-byte GPT disks. All LBAs and caller-visible counts are sectors.
// The firmware wrapper binds each call to the original disk and MediaId.
// Inspect -> select -> confirm in the UI -> apply. Neither inspection nor
// selection issues writes. A plan is single-use after the first write.
#ifndef NATIVE_DISK_PLAN_H
#define NATIVE_DISK_PLAN_H
#include "gpt.h"

typedef struct {
    void *ctx;
    uint64_t blocks;
    int (*read)(void *,uint64_t,unsigned,uint8_t *);
    int (*write)(void *,uint64_t,unsigned,const uint8_t *);
    int (*flush)(void *);
} DiskIO;
typedef struct {
    uint8_t type[16],guid[16];
    uint64_t first,last,attributes;
    uint16_t name[36];
} DiskPart;
_Static_assert(__BYTE_ORDER__==__ORDER_LITTLE_ENDIAN__&&sizeof(DiskPart)==128&&
               offsetof(DiskPart,first)==32&&offsetof(DiskPart,name)==56,"GPT entry layout");
typedef struct {
    uint64_t first,count;
    unsigned shrink;           // Existing partition number, 0 for a gap.
    uint32_t proof;            // FAT metadata as seen during discovery.
} DiskGap;
enum { DP_ALIGN=2048, DP_MIN=131072, DP_ENTRIES=128, DP_TABLE=32, DP_BATCH=128 };
typedef struct {
    uint8_t mbr[512],primary[512];
    union { uint8_t entries[DP_TABLE*512]; DiskPart part[DP_ENTRIES]; };
    uint8_t backup[512];
} DiskMap;
// Each GPT region is contiguous on disk. Both share the same entry array.
_Static_assert(offsetof(DiskMap,entries)==1024&&sizeof(DiskMap)==(DP_TABLE+3)*512,"GPT regions");
typedef struct {
    struct { uint8_t boot[512],info[512]; } record[2];
    uint32_t data,spc,used,highest,proof;
} DiskFat;
typedef struct {
    uint64_t blocks,first,count,old_first,old_count,new_count;
    uint8_t guid[16];
    unsigned blank,slots,part,shrink;
    DiskGap slot[2*DP_ENTRIES];
    DiskMap before,after;
    DiskFat original,reduced;
    uint32_t seal;
    unsigned phase;
    _Alignas(4096) uint8_t scratch[DP_BATCH*512];
} DiskPlan;
enum { DP_SCANNED=1, DP_SELECTED, DP_SAVED, DP_STOPPED };
static const uint8_t dp_esp[16]={0x28,0x73,0x2a,0xc1,0x1f,0xf8,0xd2,0x11,
                                 0xba,0x4b,0x00,0xa0,0xc9,0x3e,0xc9,0x3b};
static const uint8_t dp_data[16]={0xa2,0xa0,0xd0,0xeb,0xe5,0xb9,0x33,0x44,
                                  0x87,0xc0,0x68,0xb6,0xb7,0x26,0x99,0xc7};
static inline void dp_put32(uint8_t *b,uint32_t n){
    for(unsigned i=0;i<4;i++)b[i]=(uint8_t)(n>>(i*8));
}
static inline void dp_put64(uint8_t *b,uint64_t n){
    dp_put32(b,(uint32_t)n);dp_put32(b+4,(uint32_t)(n>>32));
}
static uint32_t dp_crc(const void *p,unsigned n){return ~crc_feed(~0u,p,n);}
static uint32_t dp_seal(const DiskPlan *p){return dp_crc(p,offsetof(DiskPlan,seal));}
static int dp_read(const DiskIO *io,uint64_t lba,unsigned n,uint8_t *b){
    return n&&n<=DP_BATCH&&lba<io->blocks&&n<=io->blocks-lba&&io->read(io->ctx,lba,n,b);
}
static int dp_same(DiskPlan *p,const DiskIO *io,uint64_t lba,unsigned n,const uint8_t *b){
    return dp_read(io,lba,n,p->scratch)&&same_bytes(p->scratch,b,n*512);
}
// UEFI 2.10 §5.3. A hybrid MBR, orphaned entry data or disagreeing GPT
// copies require recovery outside this installer. Never guess which wins.
static int dp_check_headers(const DiskMap *m,uint64_t blocks){
    const uint8_t *a=m->mbr+446;
    if(u16le(m->mbr+510)!=0xaa55||a[0]||a[4]!=0xee||u32le(a+8)!=1||
       u32le(a+12)!=(blocks-1<UINT32_MAX?(uint32_t)(blocks-1):UINT32_MAX)||!dp_zero(a+16,48))return 0;
    uint32_t crc=dp_crc(m->entries,sizeof m->entries);
    for(unsigned copy=0;copy<2;copy++){
        const uint8_t *h=copy?m->backup:m->primary;
        if(!dp_header_valid(h,blocks,copy)||u32le(h+20)||u32le(h+88)!=crc||
           !dp_zero(h+92,420))return 0;
    }
    return same_bytes(m->primary+40,m->backup+40,32);
}
static inline uint64_t dp_down(uint64_t a){return a&~(uint64_t)(DP_ALIGN-1);}
static inline uint64_t dp_up(uint64_t a){return dp_down(a+DP_ALIGN-1);}
static void dp_add(DiskPlan *p,uint64_t start,uint64_t end,unsigned shrink,uint32_t proof){
    uint64_t first=dp_up(start),limit=dp_down(end);
    if(first>=limit||limit-first<DP_MIN)return;
    uint64_t length=limit-first;
    if(length>UINT32_MAX)length=dp_down(UINT32_MAX);
    p->slot[p->slots++]=(DiskGap){first,length,shrink,proof};
}
#include "fat_tail.h"

static const char *disk_scan(DiskPlan *p,const DiskIO *io){
    if(!p)return "No space for a disk plan.";
    __builtin_memset(p,0,sizeof *p);
    if(!io||!io->read||io->blocks<DP_MIN+DP_ALIGN+33||io->blocks>UINT64_MAX/512)
        return "Unsupported disk size.";
    uint64_t blocks=p->blocks=io->blocks;
    DiskMap *m=&p->before;
    if(!dp_read(io,0,DP_TABLE+2,(uint8_t *)m)||
       !dp_read(io,blocks-33,DP_TABLE+1,p->scratch)||
       !same_bytes(m->entries,p->scratch,sizeof m->entries))
        return "Cannot read both matching GPT tables.";
    __builtin_memcpy(m->backup,p->scratch+sizeof m->entries,sizeof m->backup);
    if(dp_zero((const uint8_t *)m,sizeof *m)){
        // Only a candidate. Check the ENTIRE medium before offering to save.
        p->blank=1;p->part=1;dp_add(p,34,blocks-33,0,0);
    }else{
        if(!dp_check_headers(m,blocks))return "Unsupported or damaged GPT or protective MBR.";
        uint8_t order[DP_ENTRIES];
        unsigned used=0;
        uint64_t lo=u64le(m->primary+40),hi=u64le(m->primary+48);
        for(unsigned i=0;i<DP_ENTRIES;i++){
            const DiskPart *e=m->part+i;
            if(dp_zero(e->type,16)){
                if(!dp_zero((const uint8_t *)e,sizeof *e))return "Unallocated GPT entry contains metadata.";
                if(!p->part)p->part=i+1;
                continue;
            }
            uint64_t a=e->first,b=e->last;
            if(a<lo||b>hi||a>b||dp_zero(e->guid,16)||same_bytes(e->guid,m->primary+56,16))
                return "Invalid GPT partition range or identity.";
            for(unsigned j=0;j<used;j++){
                const DiskPart *v=m->part+order[j];
                if(same_bytes(v->guid,e->guid,16))return "Duplicate GPT partition identity.";
                if(a<=v->last&&b>=v->first)return "Overlapping GPT partitions.";
            }
            unsigned j=used++;
            while(j&&m->part[order[j-1]].first>a){order[j]=order[j-1];j--;}
            order[j]=(uint8_t)i;
        }
        if(p->part){
            uint64_t next=lo;
            for(unsigned j=0;j<used;j++){
                const DiskPart *e=m->part+order[j];
                dp_add(p,next,e->first,0,0);
                next=e->last+1;
            }
            dp_add(p,next,hi+1,0,0);
            // Show existing free extents before any plan that needs a resize.
            for(unsigned j=0;j<used;j++){
                const DiskPart *e=m->part+order[j];
                if(!same_bytes(e->type,dp_data,16)||e->attributes)continue;
                uint64_t first=e->first,end=e->last+1;
                if(end-first<2*DP_MIN||end-first>UINT32_MAX)continue;
                DiskFat f;
                if(!dp_fat(p,io,first,end-first,&f))continue;
                dp_add(p,first+dp_minimum(&f),end,order[j]+1,dp_crc(&f,sizeof f));
            }
        }
    }
    p->seal=dp_seal(p);p->phase=DP_SCANNED;
    return NULL;
}
#include "commit.h"
#endif
