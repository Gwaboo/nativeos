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
    assert(percentile(&g,100)==GAP_BINS);
    puts("PASS: jitter thresholds, percentiles and saturation");
}
