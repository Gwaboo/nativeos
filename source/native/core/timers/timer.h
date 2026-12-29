// Boot-core foreground only. A timer belongs to its caller until cancelled
// or fired. Store it in persistent memory, never on a returning stack frame.
#ifndef NATIVE_TIMER_H
#define NATIVE_TIMER_H
#include "queue.h"
static TimerQueue timers;
static TimerCallback worst_callback;
static NativeTimer wake_timer,command_wake;
static void timer_rearm(void);

static int timer_cancel(NativeTimer *t){
    int rc=queue_cancel(&timers,t);
    if(rc==TIMER_CHANGED)timer_rearm();
    return rc!=0;
}
static int timer_set(uint64_t now,uint64_t due,NativeTimer *t){
    int rc=queue_set(&timers,now,due,t);
    if(rc==TIMER_CHANGED)timer_rearm();
    return rc!=0;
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

static int timer_dispatch(uint64_t now){
    if(!queue_take(&timers,now))return 0;
    timer_rearm();
    queue_run_tracked(&timers,ordered_time,&worst_callback);
    return 1;
}
static inline uint64_t timer_delay(uint64_t now,uint64_t cap){
    return queue_delay(&timers,now,cap);
}
#endif
