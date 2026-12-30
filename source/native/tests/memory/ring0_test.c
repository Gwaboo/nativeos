// Synthetic page tables for the ring-0 NX64 address space builder.
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include <stdint.h>
#include "apps/x64/ring0.h"
int nx_enter_ring0(uint64_t entry,uint64_t cr3,uint64_t stack){
    (void)entry;(void)cr3;(void)stack;return 1;
}
int nx_enter_ring0_step(uint64_t entry,uint64_t cr3,uint64_t stack,
                        uint64_t api,uint64_t self,uint64_t state,uint64_t event){
    (void)entry;(void)cr3;(void)stack;(void)api;(void)self;(void)state;(void)event;return 0;
}
static uint64_t host_pml4[512] __attribute__((aligned(4096)));
static uint64_t host_pdpt[512] __attribute__((aligned(4096)));
static uint64_t host_pd[512] __attribute__((aligned(4096)));
static uint64_t host_pt[512] __attribute__((aligned(4096)));
static uint64_t tables[4][512] __attribute__((aligned(4096)));
int main(void){
    const uint64_t addr=UINT64_C(0x000ffffffffff000);
    const uint64_t nx=UINT64_C(1)<<63;
    const uint64_t attr1=0x1|0x2|0x8|0x10|0x20|0x40|0x80|0x100|0x1000|nx;
    const uint64_t pte_flags=0x1|0x2|0x8|0x10|0x20|0x40|0x100|0x80|nx;
    uint64_t *pml4=tables[0],*pdpt=tables[1],*pd=tables[2],*pt=tables[3];
    // Host: 1 GiB PDPTE and 2 MiB PDE with every attribute bit exercised.
    memset(tables,0x5a,sizeof tables);
    memset(host_pml4,0,sizeof host_pml4);memset(host_pdpt,0,sizeof host_pdpt);
    memset(host_pd,0,sizeof host_pd);memset(host_pt,0,sizeof host_pt);
    host_pml4[0]=(uintptr_t)host_pdpt|3;
    host_pml4[7]=0x12345067;
    host_pdpt[0]=attr1; // 1 GiB leaf at physical address zero
    host_pdpt[3]=0xabcdef03;
    assert(nx_clone_tables((uintptr_t)tables,(uintptr_t)host_pml4,NX_FULL,
                           0x1000000,0x2000000,0x5000000,0x3000000));
    assert(pml4[7]==0x12345067&&pdpt[3]==0xabcdef03);
    assert((pml4[0]&addr)==(uintptr_t)pdpt&&(pml4[0]&0x1f)==3);
    assert((pdpt[0]&addr)==(uintptr_t)pd&&(pdpt[0]&0x1f)==3);
    assert((pd[2]&addr)==(uintptr_t)pt&&(pd[2]&0x1f)==3);
    // The split 1 GiB leaf becomes 2 MiB leaves with PS, PAT and NX preserved.
    assert(pd[1]==(0x200000ULL|attr1));
    assert((pd[1]&0x80)&&(pd[1]&(1ULL<<12))&&(pd[1]&nx));
    // The 2 MiB leaf is split into identity 4 KiB pages: PAT moves to bit 7.
    assert(pt[16]==(0x410000ULL|pte_flags));
    assert(pt[31]==((0x410000ULL+15*4096)|pte_flags));
    assert(pt[48]==(0x5000000ULL|3));
    assert(pt[96]==(0x460000ULL|pte_flags));
    assert(pt[0]==0x1000000ULL|3);
    assert(pt[15]==(0x1000000ULL+15*4096)|3);
    assert(pt[32]==0x2000000ULL|3);
    assert(pt[47]==(0x2000000ULL+15*4096)|3);
    assert(pt[80]==0x3000000ULL|3);
    assert(pt[95]==(0x3000000ULL+15*4096)|3);

    // Host pointer chain: the clone copies host leaves and stays independent.
    memset(host_pml4,0,sizeof host_pml4);memset(host_pdpt,0,sizeof host_pdpt);
    memset(host_pd,0,sizeof host_pd);memset(host_pt,0,sizeof host_pt);
    host_pml4[0]=(uintptr_t)host_pdpt|3;
    host_pdpt[0]=(uintptr_t)host_pd|3;
    host_pd[2]=(uintptr_t)host_pt|3;
    for(unsigned i=0;i<512;i++)host_pt[i]=(0x400000ULL+i*4096)|3;
    memset(tables,0,sizeof tables);
    assert(nx_clone_tables((uintptr_t)tables,(uintptr_t)host_pml4,NX_FULL,
                           0x1000000,0x2000000,0x5000000,0x3000000));
    assert((pml4[0]&addr)==(uintptr_t)pdpt);
    assert((pdpt[0]&addr)==(uintptr_t)pd);
    assert((pd[2]&addr)==(uintptr_t)pt);
    assert(pt[16]==(0x410000ULL|3)&&pt[17]==(0x411000ULL|3));
    host_pt[200]=0xdeadbeef001ULL;
    assert(pt[200]==((0x400000ULL+200*4096)|3));
    assert(pt[0]==0x1000000ULL|3);

    // Bad chains are rejected.
    memset(host_pml4,0,sizeof host_pml4);
    assert(!nx_clone_tables((uintptr_t)tables,(uintptr_t)host_pml4,NX_FULL,
                            0x1000000,0x2000000,0x5000000,0x3000000));
    host_pml4[0]=(uintptr_t)host_pdpt|3;memset(host_pdpt,0,sizeof host_pdpt);
    assert(!nx_clone_tables((uintptr_t)tables,(uintptr_t)host_pml4,NX_FULL,
                            0x1000000,0x2000000,0x5000000,0x3000000));
    host_pdpt[0]=(uintptr_t)host_pd|3;memset(host_pd,0,sizeof host_pd);
    assert(!nx_clone_tables((uintptr_t)tables,(uintptr_t)host_pml4,NX_FULL,
                            0x1000000,0x2000000,0x5000000,0x3000000));
    host_pd[2]=(uintptr_t)host_pt|3;
    assert(!nx_clone_tables((uintptr_t)tables+1,(uintptr_t)host_pml4,NX_FULL,
                            0x1000000,0x2000000,0x5000000,0x3000000));
    assert(!nx_clone_tables(0,(uintptr_t)host_pml4,NX_FULL,
                            0x1000000,0x2000000,0x5000000,0x3000000));
    puts("PASS ring-0 NX64 page-table clone, 1G/2M split, PAT/NX preservation and window mapping");
    return 0;
}
