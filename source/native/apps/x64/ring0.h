// Trusted NX64 images run at CPL0 in a cloned kernel address space. The
// fixed window (code, data, stack and an optional driver scratch page)
// replaces the host identity map only while the image runs; every other host
// mapping stays reachable.
#ifndef NATIVE_NX_RING0_H
#define NATIVE_NX_RING0_H
#include "address.h"
#include "core/memory/pages.h"
// Images and IRQ handlers share the host map except for these identity
// pages. Check the complete map before publishing RAM. The holes between
// code, data/scratch and stack stay usable even on small machines.
#define NX_EXTENT(a,b) {(a)/4096,(b)/4096},
static const Extent nx_slots[]={NX_SLOTS(NX_EXTENT)};
#undef NX_EXTENT
_Static_assert(NX_MAX==0x10000&&NX_DATA+NX_MAX==NX_SCRATCH,"NX64 slot size");
static int nx_window_ok;
static unsigned nx_busy;
extern int nx_enter_ring0(uint64_t entry,uint64_t cr3,uint64_t api,uint64_t self,
                          uint64_t state,uint64_t event);
static void nx_release(NxSpace *s){
    if(!s)return;
    if(s->tables)pages_put(s->tables);
    if(s->code)pages_put((uintptr_t)s->code);
    if(s->data)pages_put((uintptr_t)s->data);
    if(s->scratch)pages_put((uintptr_t)s->scratch);
    if(s->stack)pages_put((uintptr_t)s->stack);
    __builtin_memset(s,0,sizeof *s);
}
// A Store window starts with a blank page for app_load. Programs and
// installed drivers arrive with their code, so only clear the unused tail.
static int nx_allocate(NxSpace *s,unsigned span,const uint8_t *code,unsigned bytes,int scratch){
    if(!s||!nx_window_ok||(span!=NX_SMALL&&span!=NX_FULL)||bytes>span*4096||
       (bytes&&!code))return 0;
    uint64_t cr4;
    __asm__ volatile("mov %%cr4,%0":"=r"(cr4));
    if(cr4&(1u<<12))return 0;
    *s=(NxSpace){.tables=pages_get(NX_TABLES,0)};
    if(!s->tables)return 0;
    s->code=(uint8_t *)(uintptr_t)pages_get(span,0);
    s->data=(uint8_t *)(uintptr_t)pages_get(span,0);
    s->stack=(uint8_t *)(uintptr_t)pages_get(span,0);
    if(scratch)s->scratch=(uint8_t *)(uintptr_t)pages_get(1,0);
    // A successful clone initializes all four table pages.
    if(!s->code||!s->data||!s->stack||(scratch&&!s->scratch)||
       !nx_clone_tables(s->tables,nx_host_cr3(),span,(uintptr_t)s->code,
                        (uintptr_t)s->data,(uintptr_t)s->scratch,(uintptr_t)s->stack)){
        nx_release(s);
        return 0;
    }
    if(bytes)__builtin_memcpy(s->code,code,bytes);
    __builtin_memset(s->code+bytes,0,span*4096-bytes);
    __builtin_memset(s->data,0,span*4096);
    __builtin_memset(s->stack,0,span*4096);
    if(scratch)__builtin_memset(s->scratch,0,4096);
    return 1;
}
static int nx_invoke(NxSpace *s,unsigned entry,uint64_t api,uint64_t self,uint64_t state,uint64_t event){
    nx_busy=1;
    int rc=nx_enter_ring0(NX_TEXT+entry,s->tables,api,self,state,event);
    nx_busy=0;
    return rc;
}
static int nx_call(NxSpace *s,unsigned entry){
    return nx_invoke(s,entry,0,0,0,0);
}
#endif
