// Cloned NX64 address space: host identity map retained, fixed window mapped.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "apps/x64/address.h"
static uint64_t host_pml4[512] __attribute__((aligned(4096)));
static uint64_t host_pdpt[512] __attribute__((aligned(4096)));
static uint64_t host_pd[512] __attribute__((aligned(4096)));
static uint64_t host_pt[512] __attribute__((aligned(4096)));
static uint64_t tables[NX_TABLES][512] __attribute__((aligned(4096)));
static void host_reset(void){
    memset(host_pml4,0,sizeof host_pml4);memset(host_pdpt,0,sizeof host_pdpt);
    memset(host_pd,0,sizeof host_pd);memset(host_pt,0,sizeof host_pt);
    host_pml4[0]=(uintptr_t)host_pdpt|3;host_pdpt[0]=(uintptr_t)host_pd|3;
    host_pd[2]=(uintptr_t)host_pt|3;
    for(unsigned i=0;i<512;i++)host_pt[i]=(0x400000ULL+i*4096)|3;
}
static void shared_image(void){
    static uint8_t base[2*NX_MAX];
    uint8_t file[19]={'N','X','R','1',8,0,8,0,0xc3,8};
    file[17]=9;
    memset(base,0xa5,sizeof base);
    assert(nx_unpack(base,file,sizeof file,8));
    uintptr_t value;
    memcpy(&value,base+NX_MAX,8);
    assert(value==(uintptr_t)(base+8)&&base[8]==0xc3&&!base[9]&&!base[2*NX_MAX-1]);
    assert(!nx_unpack(base,file,sizeof file,9)&&!nx_unpack(base,file,sizeof file,7));
    assert(!nx_unpack(base,file,18,8));
    file[17]=8;assert(!nx_unpack(base,file,sizeof file,8));
    file[17]=10;assert(!nx_unpack(base,file,sizeof file,8));
    file[7]=255;assert(!nx_unpack(base,file,sizeof file,8));
    host_reset();
    assert(identity_code((uintptr_t)host_pml4,0x400000,65536));
    host_pt[15]|=1ULL<<63;
    assert(!identity_code((uintptr_t)host_pml4,0x400000,65536));
    puts("PASS shared image relocation, zero fill, entry, extent and execute permissions");
}
int main(void){
    shared_image();
    uint64_t *pml4=tables[0],*pdpt=tables[1],*pd=tables[2],*pt=tables[3];
    host_reset();
    assert(nx_clone_tables((uintptr_t)tables,(uintptr_t)host_pml4,NX_SMALL,0x1000000,0x2000000,0,0x3000000));
    assert((pml4[0]&~4095ULL)==(uintptr_t)pdpt&&(pdpt[0]&~4095ULL)==(uintptr_t)pd&&(pd[2]&~4095ULL)==(uintptr_t)pt);
    assert(pt[0]==(0x1000000ULL|3)&&pt[32]==(0x2000000ULL|3)&&pt[95]==(0x3000000ULL|3));
    // Everything outside the one code, data and stack page keeps the host map.
    assert(pt[16]==(0x410000ULL|3)&&pt[33]==(0x421000ULL|3)&&pt[94]==(0x45E000ULL|3));
    memset(tables,0,sizeof tables);
    assert(nx_clone_tables((uintptr_t)tables,(uintptr_t)host_pml4,NX_FULL,0x1000000,0x2000000,0,0x3000000));
    for(unsigned i=0;i<16;i++){
        assert(pt[i]==((0x1000000ULL+i*4096)|3));
        assert(pt[32+i]==((0x2000000ULL+i*4096)|3));
        assert(pt[80+i]==((0x3000000ULL+i*4096)|3));
    }
    assert(pt[16]==(0x410000ULL|3)&&pt[48]==(0x430000ULL|3)&&pt[79]==(0x44F000ULL|3));
    // Invalid tables, alignment, spans and host chains are rejected.
    assert(!nx_clone_tables((uintptr_t)tables+1,(uintptr_t)host_pml4,NX_FULL,0x1000000,0x2000000,0,0x3000000));
    assert(!nx_clone_tables((uintptr_t)tables,(uintptr_t)host_pml4,2,0x1000000,0x2000000,0,0x3000000));
    assert(!nx_clone_tables((uintptr_t)tables,(uintptr_t)host_pml4,NX_SMALL,0x1000001,0x2000000,0,0x3000000));
    host_pml4[0]=0;
    assert(!nx_clone_tables((uintptr_t)tables,(uintptr_t)host_pml4,NX_SMALL,0x1000000,0x2000000,0,0x3000000));
    puts("PASS NX64 cloned kernel tables and fixed code, data and stack window");
    return 0;
}
