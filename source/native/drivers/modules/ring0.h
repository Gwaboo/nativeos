// Installed drivers are trusted ring-0 kernel code. Each image gets its own
// CR3 so it can use the fixed NX64 addresses without moving the kernel image.
// The cloned address space keeps every host mapping and replaces only the
// 384 KiB window occupied by code, data and stack with driver-owned pages.
#ifndef NATIVE_MODULE_RING0_H
#define NATIVE_MODULE_RING0_H
#include "core/memory/pages.h"
#include "apps/x64/address.h"

enum { DRIVER_WINDOW_BASE=NX_TEXT, DRIVER_WINDOW_END=NX_TOP };

typedef struct {
    uint64_t tables,cr3;
    uint8_t *code,*data,*scratch,*stack;
} DriverSpace;

static int driver_window_ok;

extern int nx_enter_ring0(uint64_t entry,uint64_t cr3,uint64_t stack_top);

static uint64_t r0_host_cr3(void){
    uint64_t cr3;
    __asm__ volatile("mov %%cr3,%0":"=r"(cr3));
    return cr3&UINT64_C(0x000ffffffffff000);
}

static int r0_table_flags(uint64_t entry){
    return (int)((entry&6ULL)|1ULL);
}

// Host page tables describe an identity map. Clone the branch that covers the
// NX64 window, splitting 1 GiB/2 MiB leaves where needed so the window can use
// 4 KiB pages. The original host tables are never modified.
static int r0_build_tables(uint64_t tables,uint64_t host_cr3,uint64_t code,uint64_t data,uint64_t scratch,uint64_t stack){
    if(!tables||(tables&4095)||!host_cr3||(host_cr3&4095)||
       (code&4095)||(data&4095)||(scratch&4095)||(stack&4095))return 0;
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
        // Split the 2 MiB leaf around the window into 4 KiB pages. PAT moves
        // from bit 12 to bit 7 when the leaf becomes a 4 KiB PTE.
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
    // Driver code, data and stack are supervisor RWX pages at the NX64
    // addresses. Unused parts of the 2 MiB region keep the host identity map.
    for(unsigned i=0;i<NX_FULL;i++){
        pt[i]=(code+(uint64_t)i*4096)|3;
        pt[(NX_DATA-NX_TEXT)/4096+i]=(data+(uint64_t)i*4096)|3;
        pt[(NX_TOP-NX_FULL*4096-NX_TEXT)/4096+i]=(stack+(uint64_t)i*4096)|3;
    }
    pt[(NX_SCRATCH-NX_TEXT)/4096]=scratch|3;
    pd[2]=((uint64_t)(uintptr_t)pt)|(uint64_t)r0_table_flags(pde);
    pdpt[0]=((uint64_t)(uintptr_t)pd)|(uint64_t)r0_table_flags(pe);
    pml4[0]=((uint64_t)(uintptr_t)pdpt)|(uint64_t)r0_table_flags(e0);
    return 1;
}

static int r0_allocate(DriverSpace *s,const uint8_t *code,unsigned bytes){
    if(!s||!code||!bytes||bytes>NX_MAX||!driver_window_ok)return 0;
    __builtin_memset(s,0,sizeof *s);
    uint64_t cr4;
    __asm__ volatile("mov %%cr4,%0":"=r"(cr4));
    if(cr4&(1u<<12))return 0;
    uint64_t tables=pages_get(4,0);
    uint64_t cp=pages_get(NX_FULL,0),dp=pages_get(NX_FULL,0),xp=pages_get(1,0),sp=pages_get(NX_FULL,0);
    if(!tables||!cp||!dp||!xp||!sp){
        if(tables)pages_put(tables);
        if(cp)pages_put(cp);
        if(dp)pages_put(dp);
        if(xp)pages_put(xp);
        if(sp)pages_put(sp);
        return 0;
    }
    __builtin_memset((void *)(uintptr_t)cp,0,NX_MAX);
    __builtin_memset((void *)(uintptr_t)dp,0,NX_MAX);
    __builtin_memset((void *)(uintptr_t)xp,0,4096);
    __builtin_memset((void *)(uintptr_t)sp,0,NX_MAX);
    __builtin_memcpy((void *)(uintptr_t)cp,code,bytes);
    if(!r0_build_tables(tables,r0_host_cr3(),cp,dp,xp,sp)){
        pages_put(tables);pages_put(cp);pages_put(dp);pages_put(xp);pages_put(sp);
        return 0;
    }
    s->tables=tables;s->cr3=tables;
    s->code=(uint8_t *)(uintptr_t)cp;
    s->data=(uint8_t *)(uintptr_t)dp;
    s->scratch=(uint8_t *)(uintptr_t)xp;
    s->stack=(uint8_t *)(uintptr_t)sp;
    return 1;
}

static void r0_release(DriverSpace *s){
    if(!s)return;
    if(s->code)pages_put((uintptr_t)s->code);
    if(s->data)pages_put((uintptr_t)s->data);
    if(s->scratch)pages_put((uintptr_t)s->scratch);
    if(s->stack)pages_put((uintptr_t)s->stack);
    if(s->tables)pages_put((uintptr_t)s->tables);
    __builtin_memset(s,0,sizeof *s);
}

static int r0_call(DriverSpace *s,unsigned entry){
    return nx_enter_ring0((uint64_t)NX_TEXT+entry,s->cr3,(uint64_t)NX_TOP);
}
#endif
