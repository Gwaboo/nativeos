#define main packet_tests
#include "wire_test.c"
#undef main
#include "network/phase.h"
typedef uint64_t UINT64;
static const UINT64 hz=1000;
static unsigned sends;
static UINT8 *tx_buffer(void){return tx;}
static int send(UINTN n){assert(n==342);sends++;return 1;}
#include "network/lease.h"
int main(void){
    test_nic();
    Acquisition a;
    forget_lease(&a);
    dhcp_step(&a,1,rx,0);
    assert(a.phase==NET_OFFER&&a.deadline==2001&&sends==1);
    dhcp_step(&a,100,rx,0);assert(sends==1);
    dhcp_step(&a,2001,rx,0);dhcp_step(&a,6001,rx,0);dhcp_step(&a,14001,rx,0);
    assert(sends==3&&a.phase==NET_RETRY&&a.deadline==17001);
    dhcp_step(&a,17001,rx,0);assert(!direct&&a.phase==NET_OFFER);
    reply(2);dhcp_step(&a,17002,rx,342);
    assert(a.phase==NET_ACK&&addr&&!lease);
    reply(5); // Delayed ACK from a network we just left.
    forget_lease(&a);assert(!addr&&!lease&&!server&&a.phase==NET_LINK);
    dhcp_step(&a,18000,rx,0);dhcp_step(&a,18001,rx,342);
    assert(a.phase==NET_OFFER&&!addr&&!lease);
    for(unsigned i=0;i<50;i++){
        UINT64 t=20000+i*100;
        forget_lease(&a);dhcp_step(&a,t,rx,0);
        reply(2);dhcp_step(&a,t+1,rx,342);
        assert(a.phase==NET_ACK&&addr&&!lease);
        reply(5);dhcp_step(&a,t+2,rx,342);
        assert(a.phase==NET_ONLINE&&lease==600);
    }
    puts("PASS DHCP retries, stale ACK rejection and 50 reconnects");
}
