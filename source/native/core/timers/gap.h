// Deadline lateness in TSC ticks. At most one sample per scheduled period.
#ifndef GAP_H
#define GAP_H
#include <stdint.h>
#define GAP_SAMPLES 1000
typedef struct {
    uint64_t values[GAP_SAMPLES];
    uint64_t count, worst, us1, us10, us100;
} Gaps;

static inline int store_gap(Gaps *g,uint64_t d){
    if(g->count==GAP_SAMPLES)return 0;
    g->values[g->count++]=d;
    if(d>g->worst)g->worst=d;
    return 1;
}
static inline void add_gap(Gaps *g,uint64_t d,uint64_t per_us){
    if(!store_gap(g,d))return;
    g->us1+=d>=per_us;
    g->us10+=d>=10*per_us;
    g->us100+=d>=100*per_us;
}
// Exact nearest rank, bounded to eight byte passes with no sorting or
// allocation. Skip leading zero bytes for typical sub-millisecond values.
static uint64_t percentile(const Gaps *g,unsigned pct){
    if(!g->count||!pct||pct>100)return 0;
    unsigned rank=(g->count*pct+99)/100;
    uint64_t prefix=0,mask=0;
    for(int shift=56;shift>=0;shift-=8){
        if(!(g->worst>>shift))continue;
        uint16_t bins[256]={0};
        for(unsigned i=0;i<g->count;i++){
            uint64_t d=g->values[i];
            if((d&mask)==prefix)bins[(d>>shift)&255]++;
        }
        for(unsigned j=0;j<256;j++){
            if(rank<=bins[j]){prefix|=(uint64_t)j<<shift;break;}
            rank-=bins[j];
        }
        mask|=(uint64_t)255<<shift;
    }
    return prefix;
}
#endif
