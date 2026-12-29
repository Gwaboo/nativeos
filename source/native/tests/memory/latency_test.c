#include <stdio.h>
#include <assert.h>
#include <stdint.h>
#include "native.c"

enum { N=LATENCY_MAX_KIB*(1024/CACHE_LINE) };
static LatencyLine lines[N] __attribute__((aligned(CACHE_LINE)));
static uint8_t seen[N];
static unsigned turns;
static void observe(void){turns++;}
int main(void){
    assert(latency_ps(16384,16384,800000000)==1250);
    assert(latency_ps(131072,32768,2500000000ULL)==1600);
    for(unsigned kib=16;kib<=LATENCY_MAX_KIB;kib*=2){
        unsigned n=kib*1024/CACHE_LINE;
        latency_link(lines,n,12345);
        LatencyLine *p=lines;
        zero(seen,n);
        for(unsigned i=0;i<n;i++){
            assert(p>=lines&&p<lines+n&&!seen[p-lines]);
            seen[p-lines]=1;
            p=p->next;
        }
        assert(p==lines&&latency_walk(lines,n)==lines);
    }
    LoadTimes t;
    assert(!latency_sample(lines,16,1,&t));
    hz=2500000000ULL;
    assert(!latency_sample(lines,0,1,&t)&&!latency_sample(lines,48,1,&t));
    assert(!latency_sample(lines,65536,1,&t));
    bench_turn=observe;
    assert(latency_sample(lines,128,1,&t)&&t.loads==16384);
    assert(turns==1+LATENCY_BATCHES*(t.loads/WALK_SLICE));
    assert(t.low&&t.low<=t.median&&t.median<=t.high);
    // A failed allocation must not consume any pages or return timings.
    unsigned char buf[128];
    Report r={buf,0,sizeof(buf)};
    policy.root=1;
    assert(!latency_report(&r)&&!available&&r.n);
    puts("PASS latency cycle coverage, dependent loads, timer scaling, sizes and allocation failure");
}
