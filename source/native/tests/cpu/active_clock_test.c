#include <assert.h>
#include <stdio.h>
#include "core/cpu/active_clock.h"
int main(void){
    ActiveClock zero={0,0};
    // The same clock for a full second and for 0.1% of a second.
    assert(active_mhz(zero,(ActiveClock){3100000000,800000000},800)==3100);
    assert(active_mhz(zero,(ActiveClock){3100000,800000},800)==3100);
    assert(active_mhz(zero,(ActiveClock){80000,80000},800)==800);
    assert(active_mhz(zero,(ActiveClock){200000,80000},800)==2000);
    assert(active_mhz(zero,(ActiveClock){280000,80000},800)==2800);
    assert(active_mhz(zero,(ActiveClock){309960,80000},800)==3100);
    assert(!active_mhz(zero,zero,800));
    assert(!active_mhz(zero,(ActiveClock){50,10},800));
    assert(!active_mhz(zero,(ActiveClock){UINT64_MAX,8000},800));
    assert(active_mhz((ActiveClock){UINT64_MAX-9999,UINT64_MAX-4999},
                       (ActiveClock){21000,3000},800)==3100);
    puts("PASS active clock across idle, speed changes, invalid samples and counter wrap");
}
