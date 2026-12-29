// Synthetic Q35 ACPI, PCI and VT-d registers. Production tables and
// state transitions are unchanged; mock writes can delay or refuse ACKs.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static int eq(const uint8_t *x,const uint8_t *y,unsigned n){return !memcmp(x,y,n);}
static uint16_t u16le(const uint8_t *b){uint16_t v;memcpy(&v,b,sizeof v);return v;}
static uint32_t u32le(const uint8_t *b){uint32_t v;memcpy(&v,b,sizeof v);return v;}
static uint64_t u64le(const uint8_t *b){uint64_t v;memcpy(&v,b,sizeof v);return v;}
static void val(uint8_t *p,uint64_t v,unsigned n){memcpy(p,&v,n);}
static uint8_t sum(const uint8_t *p,unsigned n){
    uint8_t s=0;
    for(unsigned i=0;i<n;i++)s+=p[i];
    return s;
}
static int acpi_valid(const uint8_t *p,unsigned n){return n>=20&&n<=1024*1024&&!sum(p,n);}
static void check(uint8_t *p,unsigned n,unsigned i){p[i]=0;p[i]=0-sum(p,n);}
typedef struct {uint32_t key,id,class_rev,assigned;} Device;
static Device devices[4];
static unsigned device_count;
static struct {int pci_incomplete;} hardware;
typedef struct {unsigned a,b,c,d;} CpuId;
static CpuId cpu_leaf(unsigned a,unsigned b){
    assert(a==1&&!b);
    return (CpuId){.b=8u<<8,.c=1u<<31,.d=1u<<19};
}
static unsigned master;
static uint32_t pci_read(unsigned key,unsigned off){
    if(key==0x80000000&&!off)return 0x29c08086;
    for(unsigned i=0;i<device_count;i++)if(devices[i].key==key){
        if(!off)return devices[i].id;
        if(off==4)return master;
        if(off==8)return devices[i].class_rev;
    }
    return UINT32_MAX;
}
static uint8_t pool[12*4096] __attribute__((aligned(4096)));
static unsigned allocated;
static void *dma_pages(unsigned n){assert(!allocated&&n<=12);allocated=n;return pool;}
static int cache_mmio(uint64_t p,unsigned n){return p==0xfed90000&&n==4096;}
static void fence(void){}
static uint64_t regs[512];
static unsigned writes,late,bad;
static uint32_t vtd_read32(unsigned off){return u32le((uint8_t*)regs+off);}
static uint64_t vtd_read64(unsigned off){assert(!(off&7)&&off<4096);return regs[off/8];}
static void vtd_write32(unsigned off,uint32_t value);
static void vtd_write64(unsigned off,uint64_t value);
#define NATIVE_VTD_TEST_REGISTERS
#include "drivers/iommu/vtd.h"
static void vtd_write32(unsigned off,uint32_t value){
    assert(off==VTD_GCMD);
    assert(value==VTD_ENABLE||value==VTD_SRTP);
    writes++;
    if(late!=off)val((uint8_t*)regs+VTD_GSTS,vtd_read32(VTD_GSTS)|value,4);
}
static void vtd_write64(unsigned off,uint64_t value){
    writes++;
    if(off==VTD_ROOT){regs[off/8]=value;return;}
    if(off==VTD_CCMD)assert(value==(VTD_BUSY|(UINT64_C(1)<<61)));
    else{
        assert(off==0xf8);
        assert(value==(VTD_BUSY|(UINT64_C(1)<<60)|(UINT64_C(3)<<48)));
    }
    regs[off/8]=late==off?value:bad==off?0:UINT64_C(1)<<(off==VTD_CCMD?59:57);
}
static void fixture(void){
    memset(&vtd,0,sizeof vtd);
    memset(regs,0,sizeof regs);
    memset(pool,0xa5,sizeof pool);
    writes=allocated=late=bad=master=0;
    hardware.pci_incomplete=0;
    devices[0]=(Device){0x80003000,0x11e81234,0x00ff0010,1};
    devices[1]=(Device){0x80004000,0x11e81234,0x00ff0010,1};
    devices[2]=(Device){0x80003800,0x00101b36,0x01080202,1};
    device_count=3;
    vtd_map=(VtdMap){.base=0xfed90000,.all=1};
    regs[0]=16;
    regs[1]=VTD_DRAINS|(47u<<16)|1536|6;
    regs[2]=0xf42;
}
static void dmar(void){
    uint8_t table[80]="DMAR";
    table[4]=80;table[8]=1;table[36]=47;table[50]=32;val(table+56,0xfed90000,8);
    table[64]=table[72]=1;table[65]=table[73]=8;table[70]=6;table[78]=8;check(table,80,9);
    vtd_capture(NULL);
    vtd_capture(table);
    assert(vtd_covers(&vtd_map,48)&&vtd_covers(&vtd_map,64)&&!vtd_covers(&vtd_map,56));
    vtd_capture(table);assert(!vtd_map.base);
    for(unsigned i=0;i<80;i++)assert(!vtd_parse(&vtd_map,table,i));
    table[41]++;assert(!vtd_parse(&vtd_map,table,80));table[41]--;
    table[69]=1;check(table,80,9);assert(!vtd_parse(&vtd_map,table,80));
    table[69]=0;table[78]=6;check(table,80,9);assert(!vtd_parse(&vtd_map,table,80));
    table[50]=24;check(table,80,9);assert(!vtd_parse(&vtd_map,table,80));
}
static void refusals(void){
    fixture();vtd_map.base=0;vtd_start();assert(!writes&&!allocated);
    fixture();vtd_map.all=0;vtd_start();assert(!writes&&!allocated);
    fixture();devices[1].key|=1u<<16;vtd_start();assert(!writes&&!allocated);
    fixture();hardware.pci_incomplete=1;vtd_start();assert(!writes&&!allocated);
    fixture();regs[VTD_ROOT/8]=1;vtd_start();assert(!writes&&!allocated);
    fixture();regs[2]&=~64u;vtd_start();assert(!writes&&!allocated);
    fixture();regs[1]&=~VTD_DRAINS;vtd_start();assert(!writes&&!allocated);
    fixture();late=VTD_GCMD;vtd_start();assert(!vtd.ready&&allocated&&!vtd_grant(devices));
    fixture();bad=VTD_CCMD;vtd_start();assert(!vtd.ready&&!vtd_grant(devices));
    fixture();late=0xf8;vtd_start();assert(!vtd.ready&&!vtd_grant(devices));
}
static void ownership(void){
    fixture();vtd_start();assert(vtd.ready&&vtd_count()==0&&allocated==10&&*vtd_status());
    VtdTables *t=vtd.tab;
    assert(t->root[0]==((uintptr_t)t->ctx|1));
    assert(t->ctx[2*56]==9&&!t->ctx[2*48]&&!t->ctx[2*64]);
    assert(!vtd_grant(devices+2));
    master=4;assert(!vtd_grant(devices));master=0;
    uintptr_t a=vtd_grant(devices),b=vtd_grant(devices+1);
    assert(a&&b&&a!=b&&a!=VTD_IOVA&&b!=VTD_IOVA);
    assert(vtd_live(devices,a)&&!vtd_live(devices,b)&&vtd_live(devices+1,b));
    assert(vtd_count()==2&&!vtd_grant(devices));
    assert(t->ctx[2*48+1]!=t->ctx[2*64+1]);
    for(unsigned n=0;n<2;n++){
        VtdDomain *s=t->domains+n;
        assert(t->ctx[2*vtd_fn(devices+n)]==((uintptr_t)s->top|1));
        assert(s->top[0]==((uintptr_t)s->middle|3)&&s->middle[0]==((uintptr_t)s->leaf|3));
        for(unsigned k=0;k<512;k++){
            if(k)assert(!s->top[k]&&!s->middle[k]);
            assert(s->leaf[k]==(k==(VTD_IOVA>>12)?((uintptr_t)s->data|3):0));
        }
    }
    memset((void*)a,0x66,4096);memset((void*)b,0x88,4096);
    assert(!vtd_revoke(devices,b)&&!vtd_revoke(devices+1,a));
    master=4;assert(!vtd_revoke(devices,a));master=0;
    bad=VTD_CCMD;
    assert(!vtd_revoke(devices,a)&&!vtd_live(devices,a)&&!t->ctx[2*48]);
    assert(!vtd_grant(devices)&&*(uint8_t*)a==0x66&&vtd_count()==2);
    bad=0;late=0xf8;assert(!vtd_revoke(devices,a));assert(!vtd_revoke(devices,a));
    late=0;regs[0xf8/8]=0;
    assert(vtd_revoke(devices,a)&&vtd_count()==1&&vtd_live(devices+1,b));
    for(unsigned i=0;i<4096;i++)assert(!((uint8_t*)a)[i]&&((uint8_t*)b)[i]==0x88);
    assert(!vtd_revoke(devices,a)&&vtd_grant(devices)==a);
    assert(vtd_revoke(devices,a)&&vtd_revoke(devices+1,b)&&!vtd_count());
    bad=0xf8;
    assert(!vtd_grant(devices)&&!t->ctx[2*48]);
    bad=0;assert(!vtd_grant(devices));
}
int main(void){
    dmar();refusals();ownership();
    puts("PASS DMAR scope, dedicated domains, 4 KiB translation, stale invalidation refusal and retry-safe revocation");
}
