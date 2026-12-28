#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
typedef uint8_t UINT8;
typedef uint16_t UINT16;
typedef uint32_t UINT32;
typedef size_t UINTN;
#include "network/wire.h"
#include "nic.h"
static void reply(UINT8 type){
    request(tx,0);cp(rx,tx,342);UINT8 *b=rx+42;
    put16(rx+34,67);put16(rx+36,68);b[0]=2;b[242]=type;
    put32(b+16,0xc0a801df);b[243]=54;b[244]=4;put32(b+245,0xc0a80101);
    b[249]=51;b[250]=4;put32(b+251,600);b[255]=255;
}
int main(void){
    test_nic();
    xid=0x55669922;
    direct=1;
    assert(request(tx,0)==342&&tx[52]==0&&!checksum(tx+14,20,0));
    assert(request(tx,1)==342&&tx[52]==0&&!checksum(tx+14,20,0));
    direct=0;
    assert(request(tx,0)==342&&tx[52]==128);
    reply(2);rx[46]^=1;assert(!dhcp(rx,342,0));rx[46]^=1;
    for(int i=0;i<342;i++)assert(!dhcp(rx,i,0));
    assert(dhcp(rx,342,0));assert(addr==0xc0a801df&&server==0xc0a80101);
    assert(request(tx,1)==342&&tx[284]==3&&get32(tx+296)==addr&&get32(tx+302)==server);
    reply(5);rx[42+245]^=1;assert(!dhcp(rx,342,1));rx[42+245]^=1;
    assert(dhcp(rx,342,1)&&lease==600);
    lease=0;
    reply(5);rx[61]^=1;assert(!dhcp(rx,342,1));rx[61]^=1;
    assert(dhcp(rx,342,1)&&server==0xc0a80101&&lease==600);
    UINT8 peer[]={2,4,7,9,11,13};
    zero(rx,2048);cp(rx,broadcast,6);cp(rx+6,peer,6);put16(rx+12,0x806);
    put16(rx+14,1);put16(rx+16,0x800);put16(rx+18,0x604);put16(rx+20,1);
    cp(rx+22,peer,6);put32(rx+28,server);put32(rx+38,addr);
    assert(respond(rx,42)==42&&eq(rx,peer,6)&&get32(rx+28)==addr&&get32(rx+38)==server&&be16(rx+20)==2);
    zero(rx,2048);cp(rx,mac,6);cp(rx+6,peer,6);put16(rx+12,0x800);
    rx[14]=0x45;put16(rx+16,43);rx[22]=57;rx[23]=1;put32(rx+26,server);put32(rx+30,addr);
    put16(rx+24,checksum(rx+14,20,0));rx[34]=8;rx[56]=5;put16(rx+36,checksum(rx+34,23,0));
    assert(respond(rx,57)==57 && !checksum(rx+14,20,0)&& !checksum(rx+34,23,0)&& rx[34]==0&&get32(rx+30)==server);
    rx[34]=8;rx[56]++;assert(!respond(rx,57));
    for(int t=0;t<50000;t++){
        reply(2);for(int i=0;i<9;i++)rx[rand()%342]=rand();
        UINTN n=rand()%2049;dhcp(rx,n,t&1);respond(rx,n);
    }
    puts("PASS: DHCP, truncation, ARP, ICMP, 50000 mutated packets");
}
