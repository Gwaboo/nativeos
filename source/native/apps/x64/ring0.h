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
static const Extent nx_slots[]={
    {NX_TEXT/4096,NX_TEXT/4096+NX_FULL},
    {NX_DATA/4096,NX_SCRATCH/4096+1},
    {NX_TOP/4096-NX_FULL,NX_TOP/4096}
};
_Static_assert(NX_DATA+NX_MAX==NX_SCRATCH,"NX64 scratch follows data");
static int nx_window_ok;
extern int nx_enter_ring0(uint64_t entry,uint64_t cr3,uint64_t stack_top);
extern int nx_enter_ring0_step(uint64_t entry,uint64_t cr3,uint64_t stack_top,
                               uint64_t api,uint64_t self,uint64_t state,uint64_t event);
static int nx_allocate_space(NxSpace *s,unsigned span,unsigned bytes,int scratch){
    if(!s||(span!=NX_SMALL&&span!=NX_FULL)||!bytes||bytes>span*4096||!nx_window_ok)return 0;
    uint64_t cr4;
    __asm__ volatile("mov %%cr4,%0":"=r"(cr4));
    if(cr4&(1u<<12))return 0;
    __builtin_memset(s,0,sizeof *s);
    uint64_t tables=pages_get(NX_TABLES,0);
    uint64_t code=pages_get(span,0),data=pages_get(span,0),stack=pages_get(span,0);
    uint64_t scratch_page=scratch?pages_get(1,0):0;
    if(!tables||!code||!data||!stack||(scratch&&!scratch_page)){
        if(tables)pages_put(tables);
        if(code)pages_put(code);
        if(data)pages_put(data);
        if(stack)pages_put(stack);
        if(scratch_page)pages_put(scratch_page);
        return 0;
    }
    __builtin_memset((void *)(uintptr_t)tables,0,NX_TABLES*4096);
    __builtin_memset((void *)(uintptr_t)code,0,span*4096);
    __builtin_memset((void *)(uintptr_t)data,0,span*4096);
    __builtin_memset((void *)(uintptr_t)stack,0,span*4096);
    if(scratch_page)__builtin_memset((void *)(uintptr_t)scratch_page,0,4096);
    if(!nx_clone_tables(tables,nx_host_cr3(),span,code,data,scratch_page,stack)){
        pages_put(tables);pages_put(code);pages_put(data);pages_put(stack);
        if(scratch_page)pages_put(scratch_page);
        return 0;
    }
    s->tables=tables;s->cr3=tables;
    s->code=(uint8_t *)(uintptr_t)code;
    s->data=(uint8_t *)(uintptr_t)data;
    s->scratch=(uint8_t *)(uintptr_t)scratch_page;
    s->stack=(uint8_t *)(uintptr_t)stack;
    s->span=span;
    return 1;
}
static int nx_allocate(NxSpace *s,unsigned span,unsigned bytes){
    return nx_allocate_space(s,span,bytes,0);
}
// Installed drivers use the full 64 KiB window plus one zeroed scratch page
// mapped at NX_SCRATCH. The code is copied into the new space.
static int nx_allocate_scratch(NxSpace *s,const uint8_t *code,unsigned bytes){
    if(!code||!bytes||bytes>NX_MAX)return 0;
    if(!nx_allocate_space(s,NX_FULL,bytes,1))return 0;
    __builtin_memcpy(s->code,code,bytes);
    return 1;
}
static void nx_release(NxSpace *s){
    if(!s)return;
    if(s->tables)pages_put(s->tables);
    if(s->code)pages_put((uintptr_t)s->code);
    if(s->data)pages_put((uintptr_t)s->data);
    if(s->scratch)pages_put((uintptr_t)s->scratch);
    if(s->stack)pages_put((uintptr_t)s->stack);
    __builtin_memset(s,0,sizeof *s);
}
static int nx_call(NxSpace *s,unsigned entry){
    return nx_enter_ring0((uint64_t)NX_TEXT+entry,s->cr3,(uint64_t)NX_TOP);
}
static int nx_step(NxSpace *s,uint64_t api,uint64_t self,uint64_t state,uint64_t event){
    return nx_enter_ring0_step((uint64_t)NX_TEXT,s->cr3,(uint64_t)NX_TOP,api,self,state,event);
}
#endif
