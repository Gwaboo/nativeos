// Absolute invariant TSC deadlines. Each owner builds its own short list.
// 0 means unused. Handle every due event before choosing a new sleep.
#ifndef LAB_DEADLINES_H
#define LAB_DEADLINES_H
#include <stdint.h>
typedef struct { uint64_t chart,stats,tcp,lease; } Deadlines;
static uint64_t remaining(uint64_t now,uint64_t next,uint64_t d){
    if(!d)return next;
    if((int64_t)(d-now)<=0)return 0;
    return d-now<next?d-now:next;
}
static uint64_t next_wait(uint64_t now,Deadlines plan,uint64_t cap){
    uint64_t left=remaining(now,cap,plan.chart);
    left=remaining(now,left,plan.stats);
    left=remaining(now,left,plan.tcp);
    return remaining(now,left,plan.lease);
}
#endif
