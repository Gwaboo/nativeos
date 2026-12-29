#ifndef NATIVE_CONTINUATION_H
#define NATIVE_CONTINUATION_H
#include <stdint.h>

extern void io_switch(uint64_t **saved);
enum { IO_STACK_PAGES=8 };
#define IO_GUARD UINT64_C(0x49524f5443414552)

// Seed io_switch's six saved registers, return PC and SysV alignment slot.
// The caller supplies a 16-byte aligned stack. Entry must never return.
static inline uint64_t *io_frame_pages(uint64_t *base,unsigned pages,void (*entry)(void)){
    *base=IO_GUARD;
    uint64_t *sp=base+pages*4096/sizeof(*base)-8;
    for(unsigned i=0;i<8;i++)sp[i]=0;
    sp[6]=(uintptr_t)entry;
    return sp;
}
static inline uint64_t *io_frame(uint64_t *base,void (*entry)(void)){
    return io_frame_pages(base,IO_STACK_PAGES,entry);
}
#endif
