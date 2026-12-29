#include "core/timers/gap.h"
#include <assert.h>
#include <stdio.h>
int main(void){
    Gaps g={0};
    for(int i=0;i<995;i++)add_gap(&g,i<500?62:68,2500);
    uint64_t samples[]={2499,2500,25000,250000,250001};
    for(int i=0;i<5;i++)add_gap(&g,samples[i],2500);
    assert(g.count==1000 && g.worst==250001);
    assert(g.us1==4 && g.us10==3 && g.us100==2);
    assert(percentile(&g,50)==62 && percentile(&g,99)==68);
    assert(percentile(&g,100)==250001);
    add_gap(&g,UINT64_MAX,2500);
    assert(g.count==1000&&g.worst==250001);
    g=(Gaps){0};
    for(unsigned i=0;i<1000;i++)
        add_gap(&g,((uint64_t)((i*73)%1000))<<40,2500);
    assert(percentile(&g,50)==(499ULL<<40));
    assert(percentile(&g,99)==(989ULL<<40));
    g=(Gaps){0};
    add_gap(&g,0,2500);add_gap(&g,UINT64_MAX,2500);
    assert(!percentile(&g,50)&&percentile(&g,99)==UINT64_MAX);
    puts("PASS: jitter thresholds, exact full-width percentiles and sample bound");
}
