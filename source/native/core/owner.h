// One producer and one foreground owner per independent hardware queue.
// The owner alone runs the driver, including the watchdog and final callback.
// Device interrupts only update a counter. Data stays pinned through retirement.
#ifndef NATIVE_OWNER_H
#define NATIVE_OWNER_H
#include "engine.h"
#include "timers/queue.h"
#include "interrupts/vectors.h"

enum { OWNER_SUBMIT=1, OWNER_INTERRUPT=2, OWNER_ALARM=4 };
typedef int (*OwnerStep)(void *context,unsigned events,Engine *turn);
typedef void (*OwnerFinish)(void *context,int status);
typedef struct {
    OwnerStep step;
    OwnerFinish finish;
    void (*late_irq)(void *context,uint64_t now);
    void *context;
    TimerQueue *clock;
    volatile uint32_t *done;
    NativeTimer alarm;
    uint32_t ticket,seen;
    int active;
} QueueOwner;

static inline uint32_t owner_word(const volatile uint32_t *p){
    return __atomic_load_n(p,__ATOMIC_ACQUIRE);
}
static inline void owner_publish(volatile uint32_t *p,uint32_t value){
    __atomic_store_n(p,value,__ATOMIC_RELEASE);
}
static void owner_alarm(NativeTimer *timer,uint64_t late);
static inline void owner_advance(QueueOwner *p,unsigned events,uint64_t now){
    Engine turn={now,INT64_MAX};
    int result=p->step(p->context,events,&turn);
    if(result==IO_PENDING){
        // IRQs can be coalesced or lost. Keep the driver's absolute
        // timeout represented even if the owner has no compute job.
        p->alarm.fire=owner_alarm;
        queue_set(p->clock,now,now+turn.delay,&p->alarm);
        return;
    }
    if(!(events&OWNER_ALARM))queue_cancel(p->clock,&p->alarm);
    p->active=0;
    p->finish(p->context,result);
    owner_publish(p->done,p->ticket);
}
static void owner_alarm(NativeTimer *timer,uint64_t late){
    QueueOwner *p=(QueueOwner *)((uint8_t *)timer - offsetof(QueueOwner,alarm));
    owner_advance(p,OWNER_ALARM,timer->due+late);
}
// The binding is immutable once published. The submitter keeps its command
// and all referenced storage unchanged until DONE, even after a client timeout.
static inline int owner_turn(uint8_t *page,TimerQueue *clock,uint64_t (*stamp)(void)){
    QueueOwner *p=__atomic_load_n((QueueOwner **)(page+AP_QUEUE_PTR),__ATOMIC_ACQUIRE);
    if(!p)return 0;
    uint32_t req=owner_word((uint32_t *)(page+AP_QUEUE_REQ));
    uint32_t irq=owner_word((uint32_t *)(page+AP_QUEUE_IRQ));
    if(req==p->ticket&&irq==p->seen)return 0;
    unsigned events=irq!=p->seen?OWNER_INTERRUPT:0;
    p->seen=irq;
    if(!p->active&&req!=p->ticket){
        p->clock=clock;
        p->done=(uint32_t *)(page+AP_QUEUE_DONE);
        p->ticket=req;p->active=1;
        owner_publish((uint32_t *)(page+AP_QUEUE_ACK),req);
        events|=OWNER_SUBMIT;
    }
    if(p->active&&events)owner_advance(p,events,stamp());
    else if((events&OWNER_INTERRUPT)&&p->late_irq)p->late_irq(p->context,stamp());
    return 1;
}
#endif
