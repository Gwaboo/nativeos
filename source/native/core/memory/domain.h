// One domain per PCI requester. IOVA equals the buffer address, so a
// driver can use the same descriptors on direct and translated machines.
// Only 4 KiB leaves. Never give a device the rest of a large RAM page.
#ifndef NATIVE_DMA_DOMAIN_H
#define NATIVE_DMA_DOMAIN_H
typedef struct { uint64_t *root; volatile uint64_t *slot; uint16_t rid,id; unsigned users; } DmaDomain;
typedef struct { uint64_t base; uint32_t count,domain; } DmaGrant;
typedef struct {
    DmaDomain devices[MAX_DEVICES];
    DmaGrant grants[EXTENTS+2]; // allocator slots plus boot storage and Ethernet
    unsigned count,levels,amd,busy,flush;
} DmaMap;
static DmaMap *domains;

// Non-coherent VT-d units require table writes to reach memory before
// invalidation. The CPU cache line size is verified at admission.
static inline void domain_clean(const void *base,unsigned bytes){
    if(!domains||!domains->flush)return;
    uintptr_t start=(uintptr_t)base,line=domains->flush;
    for(uintptr_t p=start&~(line-1);p<start+bytes;p+=line)
        __asm__ volatile("clflush (%0)"::"r"(p):"memory");
}
static uint64_t *dma_table(unsigned pages){
    uint64_t p=pages_get(pages,1);
    if(!p)return NULL;
    if(span_type(mapping_types,p,(uint64_t)pages*4096)!=MT_WB){
        pages_put(p);return NULL;
    }
    zero((void *)(uintptr_t)p,pages*4096);
    domain_clean((void *)(uintptr_t)p,pages*4096);
    return (uint64_t *)(uintptr_t)p;
}
static volatile uint64_t *dma_pte(DmaDomain *d,uint64_t a,int create){
    uint64_t *table=d->root;
    for(unsigned l=domains->levels-1;l;l--){
        uint64_t *entry=table+((a>>(12+9*l))&511);
        if(!*entry){
            if(!create)return NULL;
            uint64_t *child=dma_table(1);
            if(!child)return NULL;
            dma_release();
            *entry=(uintptr_t)child|(domains->amd?AMD_RW|1|(l<<9):3);
            domain_clean(entry,1);
        }
        table=(uint64_t *)(uintptr_t)(*entry&IO_ADDRESS);
    }
    return table+((a>>12)&511);
}
// The hardware backend owns context publication and cache invalidation.
static int domain_attach(DmaDomain *d);
static int domain_sync(DmaDomain *d,int context);
enum { GRANT_PREPARE,GRANT_MAP,GRANT_CLEAR };
static int grant_change(const DmaGrant *g,unsigned op){
    DmaDomain *d=domains->devices+g->domain;
    uint64_t flags=domains->amd?AMD_RW|1:3;
    // Walk once per leaf table. A contiguous run ends at the next 2 MiB boundary.
    uint64_t a=g->base;
    for(unsigned left=g->count;left;){
        unsigned n=512-((a>>12)&511);
        if(n>left)n=left;
        volatile uint64_t *entry=dma_pte(d,a,op==GRANT_PREPARE);
        if(!entry)return 0;
        if(op==GRANT_PREPARE){
            for(unsigned j=0;j<n;j++)if(entry[j])return 0;
        }else{
            for(unsigned j=0;j<n;j++)entry[j]=op==GRANT_MAP?(a+4096ULL*j)|flags:0;
            domain_clean((const void *)entry,n*sizeof *entry);
        }
        a+=4096ULL*n;left-=n;
    }
    if(op==GRANT_PREPARE)return 1;
    dma_release();
    if(domain_sync(d,0))return 1;
    // Unknown translation-cache state. Retain every outstanding grant
    // and its backing allocation until hardware reset.
    dma_guard.failed=1;
    return 0;
}
// Context invalidation must complete before reclaiming page directories.
static void domain_free(uint64_t *table,unsigned levels){
    if(levels>1)for(unsigned i=0;i<512;i++)
        if(table[i]&1)domain_free((void *)(uintptr_t)(table[i]&IO_ADDRESS),levels-1);
    pages_put((uintptr_t)table);
}
static int domain_close(DmaDomain *d){
    d->slot[0]=domains->amd?1:0;
    if(!domain_sync(d,1)){dma_guard.failed=1;return 0;}
    domain_free(d->root,domains->levels);
    d->root=NULL;
    return 1;
}
static int domain_retire(unsigned slot){
    DmaGrant *g=domains->grants+slot;
    if(!g->count)return 1;
    if(dma_guard.failed||domains->busy)return 0;
    domains->busy=1;
    DmaDomain *d=domains->devices+g->domain;
    int ok=d->users==1?domain_close(d):grant_change(g,GRANT_CLEAR);
    if(ok){d->users--;dma_guard.mapped-=g->count;g->count=0;}
    domains->busy=0;
    return ok;
}
static int domain_install(uint16_t rid,uint64_t start,uint64_t end){
    if(!start||end<=start||((start|end)&4095)||end>(1ULL<<(12+9*domains->levels)))return 0;
    unsigned slot=0;
    while(slot<EXTENTS&&(start>>12<live[slot].first||end>>12>live[slot].end))slot++;
    if(slot==EXTENTS){
        if(start==(uintptr_t)ring&&end-start==sizeof(*ring))slot++;
        else if(start!=(uintptr_t)nv.dma||end-start!=sizeof(*nv.dma))return 0;
    }
    DmaGrant *g=domains->grants+slot;
    unsigned n=(end-start)>>12,k=0;
    if(g->count)return g->base==start&&g->count==n&&domains->devices[g->domain].rid==rid;
    if(span_type(mapping_types,start,end-start)!=MT_WB)return 0;
    while(k<domains->count&&domains->devices[k].rid!=rid)k++;
    if(k==MAX_DEVICES)return 0;
    DmaDomain *d=domains->devices+k;
    if(!d->root){
        d->rid=rid;
        if(!domain_attach(d))return 0;
        if(k==domains->count)domains->count++;
    }
    // Prepare every intermediate page before publishing the first leaf.
    DmaGrant request={start,n,k};
    if(!grant_change(&request,GRANT_PREPARE)){
        if(!d->users)domain_close(d);
        return 0;
    }
    *g=request;
    d->users++;
    if(!grant_change(g,GRANT_MAP))return 0;
    dma_guard.mapped+=n;
    return 1;
}
static int domain_admit(uint16_t rid,uint64_t a,uint64_t end){
    if(dma_guard.failed||domains->busy)return 0;
    domains->busy=1;
    int ok=domain_install(rid,a,end);
    domains->busy=0;
    return ok;
}
#endif
