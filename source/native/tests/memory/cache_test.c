// Synthetic identity mappings. No MSRs or physical addresses are accessed.
#include <stdio.h>
#include <assert.h>
#include "native.c"
static uint64_t pml4[512] __attribute__((aligned(4096)));
static uint64_t pdpt[512] __attribute__((aligned(4096)));
static uint64_t pd[512] __attribute__((aligned(4096)));
static uint64_t pt[512] __attribute__((aligned(4096)));
static uint64_t copy_tables[5*512] __attribute__((aligned(4096)));
static void test_boot_ram(void){
    // Deliberately unordered, with an EFI stride larger than our descriptor.
    struct Record {EFI_MEMORY_DESCRIPTOR m; uint64_t padding[2];};
    struct Record map[4]={0};
    const unsigned start[]={0x428000,0x3ff000,0x44f000,0x408000};
    const unsigned count[]={39,9,18,32};
    for(unsigned i=0;i<4;i++){
        map[i].m=(EFI_MEMORY_DESCRIPTOR){.Type=EfiConventionalMemory,.Attribute=EFI_MEMORY_WB,
            .PhysicalStart=start[i],.NumberOfPages=count[i]};
    }
    boot_ram(&map[0].m,sizeof map,sizeof *map);
    assert(nx_window_ok&&managed==49&&available==49&&skipped==49);
    uint64_t page[49];
    for(unsigned i=0;i<49;i++){
        uint64_t a=page[i]=pages_get(1,i&1);
        assert(a==0x3ff000||a==0x460000||(a>=0x410000&&a<0x420000)||(a>=0x431000&&a<0x450000));
    }
    assert(!pages_get(1,0)&&!available);
    for(unsigned i=0;i<49;i++)assert(pages_put(page[i]));
    // Missing scratch RAM disables fixed-address NX64 and leaves all other RAM allocatable.
    used_ranges=managed=available=skipped=0;
    map[0].m.NumberOfPages=8;
    boot_ram(&map[0].m,sizeof map,sizeof *map);
    assert(!nx_window_ok&&managed==67&&available==67&&!skipped);
    // The same gap outside scratch and data is irrelevant to execution.
    used_ranges=managed=available=skipped=0;
    map[0].m.NumberOfPages=9;
    boot_ram(&map[0].m,sizeof map,sizeof *map);
    assert(nx_window_ok&&managed==19&&available==19&&skipped==49);
    used_ranges=managed=available=skipped=0;
    puts("PASS NX64 RAM exclusions, sparse firmware maps, DMA32 and ordinary allocations");
}
static void test_large(void){
    MemoryTypes m={.root=(uintptr_t)pml4,.mask=0x000ffffffffff000ULL};
    pml4[0]=(uintptr_t)pdpt|3;
    pdpt[0]=(uintptr_t)pd|3;
    pd[2]=(uintptr_t)pt|3;
    for(unsigned i=0;i<512;i++)pt[i]=(0x400000ULL+(i<<12))|0x83;
    pt[1]|=0x60;
    assert(ram_leaf(pd[2],0x400000,21,m.mask)==0x4010e3);
    pt[33]|=1ULL<<63;
    assert(!ram_leaf(pd[2],0x400000,21,m.mask));
    pt[33]^=1ULL<<63;pt[44]^=0x80;
    assert(!ram_leaf(pd[2],0x400000,21,m.mask));
    pt[44]^=0x80;pt[55]^=2;
    assert(!ram_leaf(pd[2],0x400000,21,m.mask));
    pt[55]^=2;pt[77]^=1;
    assert(!ram_leaf(pd[2],0x400000,21,m.mask));
    pt[77]^=1;
    assert(!ram_promote(&m,m.root,0x400000,21)&&m.root==(uintptr_t)pml4);
    assert(pages_add((uintptr_t)copy_tables,5));
    assert(ram_promote(&m,(uintptr_t)pml4,0x400000,21));
    assert(m.root==(uintptr_t)copy_tables&&available==2&&copy_tables[1026]==0x4010e3);
    assert(pd[2]==((uintptr_t)pt|3));
    for(unsigned i=0;i<512;i++)pd[i]=(0x40000000ULL+((uint64_t)i<<21))|0x83;
    pdpt[1]=(uintptr_t)pd|3;
    assert(ram_leaf(pdpt[1],0x40000000,30,m.mask)==0x40000083);
    pd[511]=0;assert(!ram_leaf(pdpt[1],0x40000000,30,m.mask));
    assert(pages_put((uintptr_t)copy_tables));
    used_ranges=managed=available=0;
    __builtin_memset(pd,0,sizeof pd);__builtin_memset(pt,0,sizeof pt);
    puts("PASS 2 MiB and 1 GiB promotion, private path, holes, permissions and cache attributes");
}
int main(void){
    test_large();
    test_boot_ram();
    assert(!policy.root&&cache_mmio(0x400000,4096));
    pml4[0]=(uintptr_t)pdpt|3;
    pdpt[0]=(uintptr_t)pd|3;
    pdpt[1]=0x40000083;
    pd[1]=0x200083;
    pd[2]=(uintptr_t)pt|3;
    pt[0]=0x400003;
    pt[1]=0x401083;
    pt[2]=0x402003;
    policy=(MemoryTypes){.root=(uintptr_t)pml4,.mask=0x000ffffffffff000ULL,
        .def=MT_WB,.pat=0x0007040100070406ULL};
    assert(span_type(&policy,0x40000000,1ULL<<30)==MT_WB);
    assert(span_type(&policy,0x200000,0x201000)==MT_WB);
    assert(span_type(&policy,0x401000,4096)==MT_WC);
    assert(span_type(&policy,0x400fff,2)==MT_MIXED);
    assert(span_type(&policy,0x403000,4096)==MT_UNKNOWN);
    assert(span_type(&policy,0x400000,UINT64_MAX)==MT_UNKNOWN);
    pd[1]|=4096;
    assert(span_type(&policy,0x200000,4096)==MT_WC);
    pd[1]=0x200083;
    pt[3]=0x402003;
    assert(!cache_mmio(0x403000,4096)&&!cache_dma((void*)0x403000,4096));
    pt[3]=0x403001;
    assert(span_type(&policy,0x403000,4096)==MT_UNKNOWN);
    cache_add_ram(0x400000,4);
    assert(managed==2&&used_ranges==2&&cache_excluded==2);
    assert(pages_get(1,1)==0x400000&&pages_get(1,1)==0x402000&&!pages_get(1,1));
    assert(!region_add(&policy,0x301000,(policy.mask&~0xfffffULL)|2048));
    assert(region_add(&policy,0x300000|MT_WT,(policy.mask&~0xfffffULL)|2048));
    assert(region_add(&policy,0x200000|MT_WB,(policy.mask&~0x1fffffULL)|2048));
    assert(span_type(&policy,0x300000,4096)==MT_WT);
    assert(span_type(&policy,0x200000,0x200000)==MT_MIXED);
    assert(region_add(&policy,0x300000|MT_UC,(policy.mask&~0xfffffULL)|2048));
    assert(cache_mmio(0x300000,0x100000)&&!cache_mmio(0x2fffff,2));
    assert(effective_type(MT_WC,MT_WB)==MT_WC);
    assert(effective_type(MT_UC,MT_WB)==MT_UC);
    assert(effective_type(MT_UC,MT_WC)==MT_WC);
    MemoryTypes clone=policy;
    clone.def=MT_UC;clone.count=0;
    clone.pat=0x0007040600070406ULL;
    DisplayRange region={0x401ff000,0x40201000,0,0};
    assert(scan_pat(&clone,&region,clone.root,0,39));
    unsigned slot=wc_slot(clone.pat,region.used);
    assert(slot==5&&wc_slot(clone.pat,255)==8);
    assert(display_clone(&clone,region,copy_tables,slot));
    assert(span_type(&clone,region.first,8192)==MT_WC);
    assert(span_type(&clone,region.first-4096,4096)==MT_UC);
    assert(span_type(&clone,region.end,4096)==MT_UC);
    assert(pdpt[1]==0x40000083&&policy.root==(uintptr_t)pml4);
    pdpt[2]=pdpt[1];
    assert(!scan_pat(&policy,&region,policy.root,0,39));
    puts("PASS 4K/2M/1G pages, PAT, MTRR boundaries, WB-only pool and MMIO guards");
}
