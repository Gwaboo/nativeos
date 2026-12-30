// Private four-level translations. There is deliberately no identity map
// of firmware, RAM, the display or device registers in an app address space.
#ifndef NATIVE_NX_ADDRESS
#define NATIVE_NX_ADDRESS
#include "image.h"
enum { NX_TEXT=0x400000,NX_FINISH=0x410000,NX_DATA=0x420000,NX_SCRATCH=0x430000,NX_TOP=0x460000,
       NX_TABLES=16,NX_W=2,NX_U=4 };
#define NX_NOEXEC (UINT64_C(1)<<63)
typedef struct {
    uint64_t (*tables)[512];
    uint8_t *code,*finish,*data;
    uint64_t *stack;
    unsigned used,span;
} NxSpace;
// Keep the descriptor outside the private allocation. A window callback
// needs only one page per region. Local programs get 64 KiB each.
enum { NX_SMALL=1,NX_FULL=NX_MAX/4096 };
#define NX_PAGES(span) (NX_TABLES+1+3*(span))
static int nx_map(NxSpace *s,uintptr_t va,uintptr_t pa,unsigned count,uint64_t flags){
    if(!count||((va|pa)&4095)||va>=(1ULL<<47)||pa>=(1ULL<<47)||
       count>((1ULL<<47)-va)/4096||count>((1ULL<<47)-pa)/4096)return 0;
    if((flags&NX_W)&&!(flags&NX_NOEXEC))return 0;
    for(;count;count--,va+=4096,pa+=4096){
        uint64_t *p=s->tables[0];
        for(unsigned shift=39;shift>12;shift-=9){
            uint64_t *slot=p+((va>>shift)&511);
            if(!*slot){
                if(s->used>=NX_TABLES)return 0;
                *slot=(uintptr_t)s->tables[s->used++]|7;
            }
            p=(uint64_t *)(uintptr_t)(*slot&~4095ULL);
        }
        unsigned index=(va>>12)&511;
        if(p[index])return 0;
        p[index]=pa|flags|1;
    }
    return 1;
}
static int nx_layout(NxSpace *s,void *memory,unsigned span,unsigned bytes){
    if(!memory||((uintptr_t)memory&4095)||(span!=NX_SMALL&&span!=NX_FULL)||
       !bytes||bytes>span*4096)return 0;
    s->tables=memory;
    s->code=(uint8_t *)(s->tables+NX_TABLES);
    s->finish=s->code+span*4096;
    s->data=s->finish+4096;
    s->stack=(uint64_t *)(s->data+span*4096);
    s->used=1;
    s->span=span;
    return nx_map(s,NX_TEXT,(uintptr_t)s->code,(bytes+4095)/4096,NX_U)&&
           nx_map(s,NX_FINISH,(uintptr_t)s->finish,1,NX_U)&&
           nx_map(s,NX_DATA,(uintptr_t)s->data,span,NX_U|NX_W|NX_NOEXEC)&&
           nx_map(s,NX_TOP-span*4096,(uintptr_t)s->stack,span,NX_U|NX_W|NX_NOEXEC);
}
static int nx_supervisor(NxSpace *s,uintptr_t va){
    return nx_map(s,va,va,1,NX_W|NX_NOEXEC);
}
#endif
