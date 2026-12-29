// NRD1 is a value ABI. A callback can request a narrowly defined action
// on its selected device. The host alone chooses PCI, memory and IRQ targets.
#ifndef NATIVE_MODULE_POLICY
#define NATIVE_MODULE_POLICY
#include <stdint.h>
#include <stddef.h>
#include "dev/tiny/include/driver.h"
enum { MODULE_MAIL=0xfe00 };
_Static_assert(sizeof(unsigned)==4&&offsetof(NativeDriver,name)==72&&
               sizeof(NativeDriver)==164&&sizeof(NativeDriver)+sizeof(NativePci)<=512-48,
               "NRD1 mailbox layout");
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
    if(!r->profile||r->profile>ND_PCI)return 0;
    if(event==ND_IDENTIFY)return !profile&&r->op==ND_IDLE;
    if(!generation||r->profile!=profile||event>ND_DETACH)return 0;
    if(r->op==ND_IDLE)return 1;
    return r->op==ND_TRANSFER&&profile==ND_EDU&&(event==ND_ATTACH||event==ND_REQUEST);
}
// An optional constraint can only narrow a profile. Generic PCI readers
// must select an exact vendor/device pair or at least one class bit.
static int module_filter(unsigned profile,unsigned id,NativePciMatch f){
    if(id&&(!(id&0xffffu)||(id&0xffffu)==0xffffu))return 0;
    return (profile!=ND_PCI||id||f.mask)&&f.mask<=0xffffffu&&!(f.cls&~f.mask)&&
           f.first<=f.last&&f.last<=255;
}
#endif
