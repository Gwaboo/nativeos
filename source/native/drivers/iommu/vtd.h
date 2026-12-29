// Intel VT-d rev. 4.1, legacy root/context tables, three-level second
// stage translation and register-based invalidation (sections 3, 6, 10).
// This profile supports the emulated Q35 root bus. Unsupported hardware
// never receives new translation settings or a loadable DMA grant.
#ifndef NATIVE_VTD_H
#define NATIVE_VTD_H
#include "dmar.h"
enum { VTD_IOVA=4096,VTD_CAP=8,VTD_ECAP=16,VTD_GCMD=24,VTD_GSTS=28,
       VTD_ROOT=32,VTD_CCMD=40,VTD_FAULT=52 };
#define VTD_ENABLE UINT32_C(0x80000000)
#define VTD_SRTP   UINT32_C(0x40000000)
#define VTD_BUSY   (UINT64_C(1)<<63)
#define VTD_DRAINS (UINT64_C(3)<<54)
typedef struct {
    uint64_t top[512],middle[512],leaf[512];
    uint8_t data[4096];
} VtdDomain;
_Static_assert(sizeof(VtdDomain)==4*4096,"isolated translation tree");
typedef struct {
    uint64_t root[512],ctx[512];
    VtdDomain domains[];
} VtdTables;
static struct {
    VtdTables *tab;
    const char *status;
    unsigned iotlb,count,ready,line;
    uint8_t index[256],held[256];
} vtd;
static inline const char *vtd_status(void){return vtd.status?vtd.status:"Not present";}
static inline unsigned vtd_count(void){return vtd.count;}

// IOMMU commands are serialized on the foreground core. This target
// completes register invalidations synchronously. Never spin if a command
// is still pending or acknowledges the wrong granularity.
#ifndef NATIVE_VTD_TEST_REGISTERS
static inline uint32_t vtd_read32(unsigned off){
    return *(volatile uint32_t*)(uintptr_t)(vtd_map.base+off);
}
static inline uint64_t vtd_read64(unsigned off){
    return *(volatile uint64_t*)(uintptr_t)(vtd_map.base+off);
}
static inline void vtd_write32(unsigned off,uint32_t value){
    *(volatile uint32_t*)(uintptr_t)(vtd_map.base+off)=value;
}
static inline void vtd_write64(unsigned off,uint64_t value){
    *(volatile uint64_t*)(uintptr_t)(vtd_map.base+off)=value;
}
#endif
// A noncoherent table walker needs explicitly published dirty lines.
// Context changes touch one naturally aligned entry, never a DMA ring.
static void vtd_publish(const void *p,unsigned bytes){
    if(vtd.line)for(unsigned i=0;i<bytes;i+=vtd.line)
        __asm__ volatile("clflush (%0)"::"r"((const uint8_t*)p+i):"memory");
    fence();
}
static int vtd_sync(void){
    if((vtd_read64(VTD_CCMD)|vtd_read64(vtd.iotlb))&VTD_BUSY)return 0;
    vtd_write64(VTD_CCMD,VTD_BUSY|(UINT64_C(1)<<61));
    if((vtd_read64(VTD_CCMD)&(VTD_BUSY|(UINT64_C(3)<<59)))!=(UINT64_C(1)<<59))return 0;
    // Global IOTLB invalidation includes both DMA read and write drains.
    vtd_write64(vtd.iotlb,VTD_BUSY|(UINT64_C(1)<<60)|(UINT64_C(3)<<48));
    return (vtd_read64(vtd.iotlb)&(VTD_BUSY|(UINT64_C(3)<<57)))==(UINT64_C(1)<<57);
}
static inline unsigned vtd_fn(const Device *d){return (d->key>>8)&255;}
static int vtd_endpoint(const Device *d){
    return d&&d->id==0x11e81234&&d->class_rev==0x00ff0010&&d->assigned&&
           (d->key&0xffff00ff)==0x80000000;
}
static int vtd_enabled(void){
    return vtd.ready&&vtd_read32(VTD_GSTS)==(VTD_ENABLE|VTD_SRTP)&&
           vtd_read64(VTD_ROOT)==(uintptr_t)vtd.tab;
}
static void vtd_start(void){
    if(!vtd_map.base||vtd.tab)return;
    vtd.status="Unsupported PCI topology";
    if(hardware.pci_incomplete||!(cpu_leaf(1,0).c&(1u<<31))||
       pci_read(0x80000000,0)!=0x29c08086)return;
    unsigned count=0;
    for(unsigned i=0;i<device_count;i++){
        Device *d=devices+i;
        if((d->key&0xffff00ff)!=0x80000000||(d->class_rev>>16)==0x0604)return;
        if(d->id==0x11e81234){
            if(!vtd_endpoint(d)||!vtd_covers(&vtd_map,vtd_fn(d)))return;
            count++;
        }
    }
    if(!count){vtd.status="No DMA modules";return;}
    vtd.status="Unsupported remapper";
    if(!cache_mmio(vtd_map.base,4096)||vtd_read32(0)!=0x10)return;
    uint64_t cap=vtd_read64(VTD_CAP),ecap=vtd_read64(VTD_ECAP);
    vtd.iotlb=((ecap>>8)&1023)*16+8;
    // Require a 39-bit adjusted width, pass-through for the existing
    // built-in controllers, read/write drains and no write-buffer flush.
    if(!(cap&512)||!(ecap&64)||(cap&VTD_DRAINS)!=VTD_DRAINS||(cap&16)||
       ((cap>>16)&63)<38||vtd.iotlb<0x88||vtd.iotlb>4088||
       count+1>=(16u<<(2*(cap&7))))return;
    unsigned aw=(cap&1024)?2:1;
    if(!(ecap&1)){
        CpuId cpu=cpu_leaf(1,0);
        unsigned line=((cpu.b>>8)&255)*8;
        if(!(cpu.d&(1u<<19))||line<16||(line&(line-1)))return;
        vtd.line=line;
    }
    vtd.status="Remapper already owned";
    if(vtd_read32(VTD_GSTS)||vtd_read64(VTD_ROOT)||vtd_read32(VTD_FAULT)||
       ((vtd_read64(VTD_CCMD)|vtd_read64(vtd.iotlb))&VTD_BUSY))return;
    unsigned pages=2+4*count;
    vtd.status="No translation memory";
    VtdTables *t=dma_pages(pages);
    if(!t)return;
    __builtin_memset(t,0,pages*4096);
    t->root[0]=(uintptr_t)t->ctx|1;
    unsigned used=0;
    for(unsigned i=0;i<device_count;i++){
        Device *d=devices+i;
        unsigned fn=vtd_fn(d);
        if(vtd_endpoint(d)){
            VtdDomain *s=&t->domains[used++];
            vtd.index[fn]=used;
            s->top[0]=(uintptr_t)s->middle|3;
            s->middle[0]=(uintptr_t)s->leaf|3;
            s->leaf[VTD_IOVA>>12]=(uintptr_t)s->data|3;
            // Each function gets a distinct nonzero domain ID. Leave its
            // context absent until the caller has disabled bus mastering.
            t->ctx[fn*2+1]=((used+1)<<8)|1;
        }else if(vtd_covers(&vtd_map,fn)){
            // Only already enumerated functions can inherit their previous
            // identity mapping. Unknown requester IDs stay absent.
            t->ctx[fn*2]=9;
            t->ctx[fn*2+1]=(1u<<8)|aw;
        }
    }
    // Reserve tables and private pages for the whole boot. Once the root
    // is published, even an ambiguous completion cannot return this RAM.
    vtd.tab=t;
    vtd_publish(t,pages*4096);
    vtd.status="Root programming failed";
    vtd_write64(VTD_ROOT,(uintptr_t)t);
    if(vtd_read64(VTD_ROOT)!=(uintptr_t)t)return;
    vtd_write32(VTD_GCMD,VTD_SRTP);
    if(vtd_read32(VTD_GSTS)!=VTD_SRTP||!vtd_sync())return;
    vtd_write32(VTD_GCMD,VTD_ENABLE);
    if(vtd_read32(VTD_GSTS)!=(VTD_ENABLE|VTD_SRTP))return;
    vtd.ready=1;
    vtd.status="Per-device translation";
}
static VtdDomain *vtd_domain(const Device *d){
    if(!vtd.tab||!vtd_endpoint(d))return NULL;
    unsigned index=vtd.index[vtd_fn(d)];
    return index?&vtd.tab->domains[index-1]:NULL;
}
static inline int vtd_owned(const Device *d,uintptr_t base){
    VtdDomain *s=vtd_domain(d);
    return s&&base==(uintptr_t)s->data&&vtd.held[vtd_fn(d)]==1;
}
static inline int vtd_live(const Device *d,uintptr_t base){
    return vtd_owned(d,base)&&vtd_enabled()&&!vtd_read32(VTD_FAULT);
}
static int vtd_fenced(const Device *d){
    return vtd_enabled()&&pci_read(d->key,0)==d->id&&pci_read(d->key,8)==d->class_rev&&
           !(pci_read(d->key,4)&4);
}
static uintptr_t vtd_grant(const Device *d){
    VtdDomain *s=vtd_domain(d);
    if(!s||!vtd_fenced(d)||vtd_read32(VTD_FAULT))return 0;
    unsigned fn=vtd_fn(d);
    if(vtd.held[fn]||vtd.tab->ctx[2*fn])return 0;
    vtd.tab->ctx[2*fn]=(uintptr_t)s->top|1;
    vtd_publish(vtd.tab->ctx+2*fn,16);
    if(!vtd_sync()||!vtd_enabled()){
        vtd.tab->ctx[2*fn]=0;
        vtd_publish(vtd.tab->ctx+2*fn,16);
        vtd.held[fn]=3;
        vtd.status="Grant quarantined";
        return 0;
    }
    vtd.held[fn]=1;
    vtd.count++;
    return (uintptr_t)s->data;
}
static int vtd_revoke(const Device *d,uintptr_t base){
    VtdDomain *s=vtd_domain(d);
    if(!s||base!=(uintptr_t)s->data||!vtd_fenced(d))return 0;
    unsigned fn=vtd_fn(d);
    if(!vtd.held[fn]||vtd.held[fn]>2)return 0;
    vtd.held[fn]=2;
    vtd.tab->ctx[2*fn]=0;
    vtd_publish(vtd.tab->ctx+2*fn,16);
    if(!vtd_sync()||!vtd_enabled()){
        vtd.status="Revoke unconfirmed";
        return 0;
    }
    __builtin_memset(s->data,0,sizeof(s->data));
    fence();
    vtd.held[fn]=0;
    vtd.count--;
    if(!vtd.count)vtd.status="Per-device translation";
    return 1;
}
#endif
