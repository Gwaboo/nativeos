#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "apps/x64/address.h"
static NxSpace s;
static uint8_t memory[NX_PAGES(NX_FULL)*4096] __attribute__((aligned(4096)));
static uint64_t translation(uintptr_t va){
    uint64_t *p=s.tables[0];
    for(unsigned shift=39;shift>12;shift-=9){
        uint64_t slot=p[(va>>shift)&511];
        if(!slot)return 0;
        assert((slot&4095)==7);
        p=(void *)(uintptr_t)(slot&~4095ULL);
    }
    return p[(va>>12)&511];
}
int main(void){
    assert(!nx_layout(&s,memory,0,1)&&!nx_layout(&s,memory,NX_FULL,NX_MAX+1));
    assert(!nx_layout(&s,memory+1,1,1));
    assert(nx_layout(&s,memory,NX_SMALL,1024));
    assert(!translation(NX_TEXT+4096)&&!translation(NX_TOP-8192));
    assert(translation(NX_TOP-4096)&&!translation(NX_DATA+4096));
    memset(memory,0,sizeof memory);
    assert(nx_layout(&s,memory,NX_FULL,4097));
    assert(translation(NX_TEXT)==((uintptr_t)s.code|5));
    assert(translation(NX_TEXT+4096)==((uintptr_t)(s.code+4096)|5));
    assert(!translation(NX_TEXT+8192));
    assert(translation(NX_FINISH)==((uintptr_t)s.finish|5));
    assert(!nx_supervisor(&s,NX_DATA)&&!nx_supervisor(&s,NX_FINISH));
    assert(!nx_map(&s,0x500000,0x500000,1,NX_U|NX_W));
    assert(nx_supervisor(&s,0x502000));
    assert(translation(0x502000)==(0x502003ULL|NX_NOEXEC));
    for(unsigned n=0;n<16;n++){
        uint64_t off=n*4096;
        assert(translation(NX_DATA+off)==(((uintptr_t)s.data+off)|7|NX_NOEXEC));
        assert(translation(NX_TOP-NX_MAX+off)==(((uintptr_t)s.stack+off)|7|NX_NOEXEC));
    }
    assert(!translation(NX_TOP-NX_MAX-1)&&!translation(NX_TOP));
    assert(!translation(0)&&!translation(NX_DATA+65536)&&!translation(NX_TEXT-1));
    assert(!nx_map(&s,1ULL<<47,4096,1,0));
    assert(!nx_map(&s,(1ULL<<47)-4096,4096,2,0));
    assert(!nx_map(&s,1,0x100000,1,0));
    assert(!nx_map(&s,0x100000,1,1,0));
    for(unsigned i=1;i<=NX_TABLES;i++)if(!nx_supervisor(&s,(uint64_t)i<<39))break;
    assert(s.used==NX_TABLES&&!nx_supervisor(&s,1ULL<<46));
    puts("PASS NX64 RX/RW separation, supervisor mappings, unmapped guards and table exhaustion");
}
