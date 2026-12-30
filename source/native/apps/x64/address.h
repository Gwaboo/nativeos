// NX64 images execute as trusted ring-0 kernel code. Each launch gets a
// cloned kernel address space that keeps every host mapping and replaces only
// the code, data, scratch and stack pages at the fixed addresses below.
#ifndef NATIVE_NX_ADDRESS
#define NATIVE_NX_ADDRESS
#define NX_TEXT 0x400000
#define NX_DATA 0x420000
#define NX_SCRATCH 0x430000
#define NX_TOP 0x460000
// The allocator and the entry stub must agree on which translations change.
#define NX_SLOTS(X) X(NX_TEXT,NX_TEXT+0x10000) X(NX_DATA,NX_SCRATCH+4096) X(NX_TOP-0x10000,NX_TOP)
#ifndef __ASSEMBLER__
#include "image.h"
enum { NX_TABLES=4 };
enum { NX_SMALL=1,NX_FULL=NX_MAX/4096 };
typedef struct {
    uint64_t tables;
    uint8_t *code,*data,*scratch,*stack;
} NxSpace;
// Four table pages plus span pages each for code, data and stack. Installed
// drivers add one scratch page at NX_SCRATCH.
#define NX_PAGES(span) (NX_TABLES+3*(span))
static int nx_table_flags(uint64_t entry){
    return (int)((entry&6ULL)|1ULL);
}
static uint64_t nx_host_cr3(void){
    uint64_t cr3;
    __asm__ volatile("mov %%cr3,%0":"=r"(cr3));
    return cr3&UINT64_C(0x000ffffffffff000);
}
// Copy the host's four-level identity map, splitting the 1 GiB and 2 MiB
// leaves that cover the NX64 window so the window can use 4 KiB pages. The
// original host tables are never modified; every other host mapping stays.
// A nonzero scratch page replaces the identity mapping at NX_SCRATCH.
static int nx_clone_tables(uint64_t tables,uint64_t host_cr3,unsigned span,
                           uint64_t code,uint64_t data,uint64_t scratch,uint64_t stack){
    if(!tables||(tables&4095)||!host_cr3||(host_cr3&4095)||
       (code&4095)||(data&4095)||(scratch&4095)||(stack&4095)||
       (span!=NX_SMALL&&span!=NX_FULL))return 0;
    uint64_t *pml4=(uint64_t *)(uintptr_t)tables;
    uint64_t *pdpt=pml4+512,*pd=pdpt+512,*pt=pd+512;
    const uint64_t addr=UINT64_C(0x000ffffffffff000);
    uint64_t *host_pml4=(uint64_t *)(uintptr_t)host_cr3;
    uint64_t e0=host_pml4[0];
    if(!(e0&1))return 0;
    __builtin_memcpy(pml4,host_pml4,4096);
    uint64_t hpdp=e0&addr;
    if(!hpdp)return 0;
    uint64_t *host_pdpt=(uint64_t *)(uintptr_t)hpdp;
    __builtin_memcpy(pdpt,host_pdpt,4096);
    uint64_t pe=host_pdpt[0];
    if(!(pe&1))return 0;
    if(pe&0x80){
        // Split a 1 GiB leaf into 2 MiB leaves covering the same range.
        uint64_t base=pe&UINT64_C(0x000fffffc0000000);
        uint64_t attr=(pe&((1ULL<<30)-1))|(pe&(1ULL<<63));
        for(unsigned i=0;i<512;i++)
            pd[i]=(base+(uint64_t)i*0x200000ULL)|attr;
    }else{
        uint64_t hpd=pe&addr;
        if(!hpd)return 0;
        __builtin_memcpy(pd,(void *)(uintptr_t)hpd,4096);
    }
    uint64_t pde=pd[2];
    if(!(pde&1))return 0;
    if(pde&0x80){
        // Split the 2 MiB leaf into identity 4 KiB pages: PAT moves from
        // bit 12 to bit 7 when the leaf becomes a 4 KiB PTE.
        uint64_t base=pde&UINT64_C(0x000fffffffe00000);
        uint64_t attr=(pde&0x17fULL)|(pde&(1ULL<<63));
        if(pde&(1ULL<<12))attr|=(1ULL<<7);
        for(unsigned i=0;i<512;i++)
            pt[i]=(base+(uint64_t)i*4096)|attr;
    }else{
        uint64_t hpt=pde&addr;
        if(!hpt)return 0;
        __builtin_memcpy(pt,(void *)(uintptr_t)hpt,4096);
    }
    // Code, data, scratch and stack are supervisor RWX pages at the fixed
    // NX64 addresses. The rest of the 2 MiB region keeps the host identity map.
    for(unsigned i=0;i<span;i++){
        pt[i]=(code+(uint64_t)i*4096)|3;
        pt[(NX_DATA-NX_TEXT)/4096+i]=(data+(uint64_t)i*4096)|3;
        pt[(NX_TOP-span*4096-NX_TEXT)/4096+i]=(stack+(uint64_t)i*4096)|3;
    }
    if(scratch)pt[(NX_SCRATCH-NX_TEXT)/4096]=scratch|3;
    pd[2]=((uint64_t)(uintptr_t)pt)|(uint64_t)nx_table_flags(pde);
    pdpt[0]=((uint64_t)(uintptr_t)pd)|(uint64_t)nx_table_flags(pe);
    pml4[0]=((uint64_t)(uintptr_t)pdpt)|(uint64_t)nx_table_flags(e0);
    return 1;
}
#endif
#endif
