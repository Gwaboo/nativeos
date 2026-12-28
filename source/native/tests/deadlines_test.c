#include <assert.h>
#include <stdio.h>
#include "core/timers/deadlines.h"
int main(void){
    Deadlines d={10,5,2,0};
    assert(next_wait(0,d,100)==2);
    assert(next_wait(2,d,100)==0);
    d.tcp=0;assert(next_wait(2,d,100)==3);
    d.lease=4;assert(next_wait(2,d,100)==2);
    d.lease=d.stats;assert(!next_wait(5,d,100));
    d.lease=d.stats=0;assert(next_wait(5,d,100)==5);
    assert(next_wait(5,d,3)==3);
    assert(!next_wait(11,d,20));assert(next_wait(UINT64_MAX-1,d,100)==12);
    puts("PASS deadlines, ties, cancellation, late and earlier events");
}
