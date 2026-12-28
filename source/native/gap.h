// Intervals between consecutive fenced timestamp reads, including loop cost.
#ifndef GAP_H
#define GAP_H
#include <stdint.h>
#define GAP_BINS 1024
typedef struct {
    uint32_t bins[GAP_BINS+1];
    uint64_t count, worst, us1, us10, us100;
} Gaps;

static inline void add_gap(Gaps *g,uint64_t d,uint64_t per_us){
    g->bins[d<GAP_BINS?d:GAP_BINS]++;
    g->count++;
    if(d>g->worst)g->worst=d;
    g->us1+=d>=per_us;
    g->us10+=d>=10*per_us;
    g->us100+=d>=100*per_us;
}
static unsigned percentile(const Gaps *g,unsigned pct){
    uint64_t target=(g->count*pct+99)/100;
    for(unsigned i=0;i<GAP_BINS;i++){
        if(g->bins[i]>=target)return i;
        target-=g->bins[i];
    }
    return GAP_BINS; // Saturated bin means "at least", never an exact value.
}
#endif
