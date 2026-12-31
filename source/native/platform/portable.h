// Shared target checks for pre-boot install and post-handoff storage.
// A Live build never obtains a namespace or falls back to the Dell profile.
#ifndef NATIVE_PORTABLE_H
#define NATIVE_PORTABLE_H
#include "../packages/source.h"
#include "../boot/disk/gpt.h"
typedef struct {
    uint8_t magic[8],guid[16];
    uint64_t first,count;
    uint8_t part,ram;
    uint16_t sector; // Zero in existing 512-byte profiles.
    uint32_t serial,ns,crc; // ns=0 for direct SATA, otherwise NVMe NSID
} NativeProfile;
_Static_assert(sizeof(NativeProfile)==56,"on-disk volume binding");
enum { LIVE_SECTORS=65536 };
static NativeProfile binding;
static uint8_t *live_ram;
static unsigned live_mode;
int portable_live(void){return live_mode;}
static unsigned seed_size;
static uint8_t seed_data[STORE_LIMIT];
unsigned portable_seed(const uint8_t **out){*out=seed_data;return seed_size;}
static unsigned profile_bytes(const NativeProfile *m){return m->sector?m->sector:512;}
static int profile_valid(const NativeProfile *m){
    unsigned bytes=profile_bytes(m);
    return same_bytes(m->magic,(const uint8_t*)"NATIVE01",8)&&
        !dp_zero(m->guid,16)&&m->part&&m->part<=128&&m->ram<=1&&(!m->ram||!m->ns)&&m->ns!=UINT32_MAX&&
        disk_sector_ok(bytes)&&m->first>=dp_table(bytes)+2&&m->count>=disk_min(bytes)&&m->count<=UINT32_MAX&&m->first<=UINT64_MAX-m->count&&
        m->crc==~crc_feed(~0u,(const uint8_t*)m,offsetof(NativeProfile,crc));
}
static int profile_matches(const BootDisk *d,const NativeProfile *m){
    return profile_valid(m)&&d->bytes==profile_bytes(m)&&m->part==d->part&&
        m->first==d->first&&m->count==d->count&&same_bytes(d->guid,m->guid,16);
}
static int platform_boot_disk(const BootDisk *d){
    return !live_mode&&profile_matches(d,&binding);
}
static int platform_power_allowed(unsigned stage,uint32_t controller){
    (void)stage;(void)controller;
    return 0; // No Dell-specific frequency policy on portable media.
}
static int lab_range(uint64_t rel,unsigned n){
    uint64_t count=live_mode?LIVE_SECTORS:binding.count;
    return n&&rel<count&&n<=count-rel;
}
// Verify both GPT tables and reject aliases, overlaps and read-only targets.
// Recheck the partition label, volume serial and FAT bounds on every boot.
static int portable_layout(BootDisk *d,uint32_t *serial){
    if(!disk_sector_ok(d->bytes)||d->blocks<disk_min(d->bytes)+2*dp_table(d->bytes)+3||
       d->count<disk_min(d->bytes)||d->count>UINT32_MAX||
       !d->read_one||!d->part||d->part>128||d->first>=d->blocks||d->count>d->blocks-d->first)return 0;
    if(dp_zero(d->guid,16))return 0;
    uint8_t identity[32]; // usable LBA range and disk GUID
    uint32_t want=0;
    for(unsigned copy=0;copy<2;copy++){
        const uint8_t *p=d->read_one(copy?d->blocks-1:1);
        if(!dp_header_valid(p,d->blocks,d->bytes,copy))return 0;
        if(!copy){
            __builtin_memcpy(identity,p+40,sizeof identity);
            want=u32le(p+88);
        }else if(!same_bytes(identity,p+40,sizeof identity)||u32le(p+88)!=want)return 0;
        uint64_t lo=u64le(p+40),hi=u64le(p+48),t=u64le(p+72);
        uint32_t crc=~0u;
        for(unsigned i=0;i<dp_table(d->bytes);i++){
            p=d->read_one(t+i);
            if(!p)return 0;
            crc=crc_feed(crc,p,d->bytes);
            for(unsigned j=0;j<d->bytes/128;j++,p+=128){
                int target=i*(d->bytes/128)+j+1==d->part;
                if(!target&&dp_zero(p,16))continue;
                uint64_t a=u64le(p+32),b=u64le(p+40);
                if(a<lo||b>hi||a>b)return 0;
                if(target){
                    if(u64le(p+48)||!gpt_target(d,p))return 0;
                }else if((a<d->first+d->count&&b>=d->first)||same_bytes(p+16,d->guid,16))return 0;
            }
        }
        if(~crc!=want)return 0;
    }
    Volume v={.disk=*d,.next_budget=1};
    const uint8_t *p=fat_open(&v);
    if(!p||p[16]!=2||u32le(p+32)!=d->count||!same_bytes(p+71,(const uint8_t*)"NATIVEOS   ",11))return 0;
    *serial=u32le(p+67);
    return 1;
}
// Construct an empty 32 MiB FAT16 volume in owner-allocated RAM only.
// FatFs creates the workspace directory and validates the result.
static void live_format(uint8_t *p){
    // The caller has zeroed all pages. 1 reserved sector, two FATs of
    // 64 sectors each, 512 root entries and four sectors per cluster.
    p[0]=0xeb;p[1]=0x3c;p[2]=0x90;
    for(int i=0;i<8;i++)p[3+i]="NATIVEOS"[i];
    p[12]=2;p[13]=4;p[14]=1;p[16]=2;p[18]=2;p[21]=0xf8;p[22]=64;
    p[24]=32;p[26]=64;p[34]=1;p[36]=0x80;p[38]=0x29;
    for(int i=0;i<19;i++)p[43+i]="NATIVE RAM FAT16   "[i];
    p[510]=0x55;p[511]=0xaa;
    for(int i=1;i<=65;i+=64){
        uint8_t *fat=p+i*512;
        fat[0]=0xf8;fat[1]=fat[2]=fat[3]=0xff;
    }
}
#endif
