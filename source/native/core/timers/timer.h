// Boot-core foreground only. A timer belongs to its caller until cancelled
// or fired. Store it in persistent memory, never on a returning stack frame.
#ifndef NATIVE_TIMER_H
#define NATIVE_TIMER_H
#include "units.h"
typedef struct NativeTimer NativeTimer;
struct NativeTimer {
    uint64_t due;
    NativeTimer *next;
    void (*fire)(NativeTimer *self,uint64_t late_ticks);
};
static struct {
    NativeTimer *head,*ready;
    uint64_t fired,last_late,worst_late;
    unsigned dispatching,woke;
} timers;
static NativeTimer wake_timer,command_wake;
static void timer_rearm(void);

static int timer_unlink(NativeTimer **p,NativeTimer *t){
    while(*p&&*p!=t)p=&(*p)->next;
    if(!*p)return 0;
    *p=t->next;t->next=NULL;
    return 1;
}
static int timer_cancel(NativeTimer *t){
    if(!t)return 0;
    int first=timers.head==t;
    int removed=timer_unlink(&timers.head,t)||timer_unlink(&timers.ready,t);
    if(first)timer_rearm();
    return removed;
}
// Compare against the same now even when one deadline is already late.
// Equal deadlines retain submission order. Tick zero is a valid timestamp.
static int timer_set(uint64_t now,uint64_t due,NativeTimer *t){
    if(!t)return 0;
    int64_t left=(int64_t)(due-now);
    if(left==INT64_MIN)return 0;
    int first=timers.head==t;
    if(!timer_unlink(&timers.head,t))timer_unlink(&timers.ready,t);
    NativeTimer **p=&timers.head;
    while(*p&&(int64_t)((*p)->due-now)<=left)p=&(*p)->next;
    t->due=due;t->next=*p;*p=t;
    if(timers.head==t){
        if(left>0)timer_rearm();
    }else if(first)timer_rearm();
    return 1;
}
static inline int timer_at_ticks(uint64_t due,NativeTimer *t){
    return timer_set(ordered_time(),due,t);
}
static inline int timer_after_ticks(uint64_t delta,NativeTimer *t){
    uint64_t start=ordered_time();
    return delta<=INT64_MAX&&timer_set(start,start+delta,t);
}
static inline int wake_at_ticks(uint64_t when){return timer_at_ticks(when,&wake_timer);}
static inline int wake_in_ticks(uint64_t n){return timer_after_ticks(n,&wake_timer);}
static inline int wake_cancel(void){return timer_cancel(&wake_timer);}
#define TIMER_UNITS(unit) \
static inline int timer_after_##unit(uint64_t n,NativeTimer *t){ \
    uint64_t start=ordered_time(),delta=ticks_##unit(n); \
    return hz&&delta<=INT64_MAX&&timer_set(start,start+delta,t); \
} \
static inline int wake_in_##unit(uint64_t n){return timer_after_##unit(n,&wake_timer);}
TIMER_UNITS(ns)
TIMER_UNITS(us)
TIMER_UNITS(ms)
TIMER_UNITS(seconds)
#undef TIMER_UNITS

// Keep a snapshot of this batch. Callbacks may cancel other ready timers,
// rearm themselves or enqueue immediate work for the next engine pass.
// The initial probe can use a relaxed TSC read. An older observation
// only defers work. Measure lateness at the actual call with ordered_time.
static void timer_dispatch(uint64_t now){
    if(!timers.head||tick_before(now,timers.head->due)||timers.dispatching)return;
    timers.dispatching=1;
    timers.ready=timers.head;
    NativeTimer *tail=timers.head;
    while(tail->next&&!tick_before(now,tail->next->due))tail=tail->next;
    timers.head=tail->next;tail->next=NULL;
    timer_rearm();
    while(timers.ready){
        NativeTimer *t=timers.ready;
        timers.ready=t->next;t->next=NULL;
        if(!t->fire){timers.woke=1;continue;}
        uint64_t late=ordered_time()-t->due;
        timers.fired++;timers.last_late=late;
        if(late>timers.worst_late)timers.worst_late=late;
        t->fire(t,late);
    }
    timers.dispatching=0;
}
static inline uint64_t timer_delay(uint64_t now,uint64_t cap){
    if(!timers.head)return cap;
    uint64_t left=timers.head->due-now;
    if((int64_t)left<=0)return 0;
    return left<cap?left:cap;
}
#endif
