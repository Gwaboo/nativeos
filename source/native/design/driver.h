// PRIVATE built-in driver contract. Never export this table to an application.
#ifndef NATIVE_DESIGN_DRIVER_H
#define NATIVE_DESIGN_DRIVER_H
#include <stdint.h>

enum { ND_REVISION=1 };
typedef struct {
    uint32_t id;           // vendor in low 16, device in high 16
    uint32_t class_rev;    // class:subclass:interface:revision
} NdPciId;
typedef struct {
    uint32_t id, class_rev, mask; // Exact ID. Mask applies only to class_rev.
} NdPciRule;
enum { ND_START=1, ND_QUIESCE=2 };
enum { ND_FAILED=-1, ND_PENDING=0, ND_DONE=1, ND_BUSY=-2 };

// The host holds one binding per device generation. A pending transition
// must arrange a wake through the existing device owner before returning.
typedef struct {
    uint32_t bytes, revision;
    const char *id;
    const NdPciRule *rules;
    uint32_t rule_count;
    uint32_t state_bytes;
    int32_t (*control)(void *state,uint64_t binding,uint32_t transition);
} NdPciDriver;

static inline int nd_matches(const NdPciDriver *d,NdPciId key){
    if(!d||d->bytes<sizeof(*d)||d->revision!=ND_REVISION||!d->rules)return 0;
    for(uint32_t i=0;i<d->rule_count;i++){
        const NdPciRule *r=d->rules+i;
        if(r->id==key.id&&((r->class_rev^key.class_rev)&r->mask)==0)return 1;
    }
    return 0;
}
#endif
