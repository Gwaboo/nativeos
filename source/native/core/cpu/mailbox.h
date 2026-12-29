// The BSP is the sole mailbox and ICR producer. Reserve a non-busy ICR
// before publishing to a halted worker. A failed reservation leaves the
// command unchanged. A monitored worker needs just the mailbox store.
#ifndef NATIVE_MAILBOX_H
#define NATIVE_MAILBOX_H
#include "../interrupts/vectors.h"
enum { AP_SPEED=0x280, AP_ACK=0x300, AP_ID=0x308, AP_HINT=0x30c };
static inline void worker_publish(volatile uint32_t *p,unsigned offset,uint32_t word,int kick){
    __atomic_store_n(p+offset/4,word,__ATOMIC_RELEASE);
    if(kick)speed_deliver(p[AP_ID/4],VECTOR_WORKER);
    else fence();
}
static inline int worker_post(volatile uint32_t *p,unsigned offset,uint32_t word){
    int kick=p[AP_HINT/4]==UINT32_MAX;
    if(kick&&!speed_icr_idle())return 0;
    worker_publish(p,offset,word,kick);
    return 1;
}
// Every online AP takes the same package request. A single all-except-self
// IPI covers the whole set after all three stores. Job IPIs stay targeted.
static int speed_post(unsigned ratio){
    if(!speed_ready||ratio<8||ratio>31)return 0;
    int kick=0;
    for(unsigned i=0;i<3;i++){
        volatile uint32_t *p=speed_pages[i];
        if(!p[AP_ACK/4]||p[AP_ID/4]!=p[0x200/4])return 0;
        kick|=p[AP_HINT/4]==UINT32_MAX;
    }
    if(kick&&!speed_icr_idle())return 0;
    uint32_t word=(++speed_sequence<<8)|ratio;
    for(unsigned i=0;i<3;i++)speed_pages[i][AP_SPEED/4]=word;
    if(kick)speed_deliver(0,(3u<<18)|VECTOR_WORKER);
    else fence();
    return 1;
}
#endif
