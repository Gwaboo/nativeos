// Store windows, programs and drivers all use the boot CPU's identity map.
#ifndef NATIVE_NX_RING0_H
#define NATIVE_NX_RING0_H
#include "image.h"
#include "core/memory/identity.h"
#include "core/memory/pages.h"
enum { NX_SMALL=1,NX_FULL=NX_MAX/4096 };
#define NX_PAGES(span) (3*(span))
typedef struct {
    uint8_t *code,*data,*scratch,*top;
} NxSpace;
static unsigned nx_busy;
extern int nx_enter_shared(uint64_t entry,uint64_t top,uint64_t api,uint64_t self,
                           uint64_t state,uint64_t event);
static void nx_release(NxSpace *s){
    if(s&&s->code){
        pages_put((uintptr_t)s->code);
        *s=(NxSpace){0};
    }
}
// One allocation holds text, data, optional driver scratch, then stack.
// The base is aligned to the largest alignment the compiler accepts.
static int nx_allocate(NxSpace *s,const uint8_t *code,unsigned bytes,unsigned entry,int scratch){
    if(!s||bytes>NX_MAX||(code?entry>=bytes:bytes||entry||scratch))return 0;
    unsigned span=code?NX_FULL:NX_SMALL;
    unsigned size=span*4096;
    uint8_t *base=(uint8_t *)(uintptr_t)pages_aligned(NX_PAGES(span)+scratch,0,span);
    if(!base)return 0;
    if(!identity_code(identity_root,(uintptr_t)base,size)||
       (code&&!nx_unpack(base,code,bytes,entry))){
        pages_put((uintptr_t)base);
        return 0;
    }
    if(!code)__builtin_memset(base,0,2*size);
    __builtin_memset(base+2*size,0,size+scratch*4096);
    *s=(NxSpace){.code=base,.data=base+size,.scratch=scratch?base+2*size:NULL,
                 .top=base+3*size+scratch*4096};
    return 1;
}
static int nx_invoke(NxSpace *s,unsigned entry,uint64_t api,uint64_t self,uint64_t state,uint64_t event){
    nx_busy=1;
    int rc=nx_enter_shared((uintptr_t)s->code+entry,(uintptr_t)s->top,api,self,state,event);
    nx_busy=0;
    return rc;
}
static int nx_call(NxSpace *s,unsigned entry){
    return nx_invoke(s,entry,0,0,0,0);
}
#endif
