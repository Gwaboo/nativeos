// NRD1 is a value ABI. A callback can request a narrowly defined action
// on its selected device. The host alone chooses PCI, memory and IRQ targets.
#ifndef NATIVE_MODULE_POLICY
#define NATIVE_MODULE_POLICY
#include <stdint.h>
#include <stddef.h>
#include "dev/tiny/include/driver.h"
enum { MODULE_MAIL=0xfe00 };
_Static_assert(sizeof(unsigned)==4&&offsetof(NativeDriver,name)==72&&
               sizeof(NativeDriver)<=512-48,"NRD1 mailbox layout");
static int module_string(const char *s,unsigned cap){
    for(unsigned i=0;i<cap;i++){
        if(!s[i])return 1;
        if(s[i]<32||s[i]>126)return 0;
    }
    return 0;
}
static int module_valid(const NativeDriver *r,unsigned event,unsigned profile,
                        uint32_t id,uint32_t cls,unsigned generation){
    if(r->magic!=ND_MAGIC||r->abi!=ND_ABI||r->event!=event||r->id!=id||
       r->class_rev!=cls||r->generation!=generation||!r->name[0]||
       !module_string(r->name,sizeof r->name)||!module_string(r->status,sizeof r->status))return 0;
    if(r->profile!=ND_EDU&&r->profile!=ND_PCH&&r->profile!=ND_SATA)return 0;
    if(event==ND_IDENTIFY)return !profile&&r->op==ND_IDLE;
    if(!generation||r->profile!=profile||event>ND_DETACH)return 0;
    if(r->op==ND_IDLE)return 1;
    return r->op==ND_TRANSFER&&profile==ND_EDU&&(event==ND_ATTACH||event==ND_REQUEST);
}
// Keep passive read profiles separate from the bus-master capability.
// Never match by PCI location or accept a register offset from the file.
static inline int module_sensor(unsigned profile,uint32_t id,uint32_t cls){
    if(!id||(id&65535)==65535)return 0;
    if(profile==ND_PCH)
        return (id==0xa2b18086||id==0xa1318086)&&(cls>>8)==0x118000;
    return profile==ND_SATA&&(cls>>8)==0x010601;
}
#endif
