// Offline test. Only exercise in-memory receive descriptors and packet parsing.
// No real PCI or firmware functions are called.
#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "native.c"
static Area simulated __attribute__((aligned(4096)));
// The driver uses a 32-bit BAR. This host test is linked without PIE.
static UINT16 registers[32];
static void deliver(const UINT8 *pkt,UINTN size,UINT32 flags){
    assert(size<=1514);
    unsigned i=rd;
    assert(ring->r[i].flags&OWN);
    assert(ring->r[i].buf==(UINTN)payload(i));
    cp(payload(i),pkt,size);
    ring->r[i].flags=(ring->r[i].flags&END)|flags|(size+4);
    UINTN n=receive();
    assert(n==((flags&SINGLE)==SINGLE && !(flags&0x00200000)?size:0));
    if(n)assert(eq(rx,pkt,n));
    assert(ring->r[i].flags==(OWN|RX_BYTES|(i==NR-1?END:0)));
}
#include "nic.h"
int main(int argc,char **argv){
    test_nic();
    assert(argc==2);
    FILE *f=fopen(argv[1],"rb");assert(f);
    uint32_t h[6];assert(fread(h,4,6,f)==6&&h[0]==0xa1b2c3d4&&h[5]==1);
    assert(cache_supported());
    ring=&simulated;for(unsigned i=0;i<NR;i++)refill(i);
    UINT8 buf[4][342];
    for(int i=0;i<4;i++)assert(fread(h,4,4,f)==4&&h[2]==342&&fread(buf[i],1,342,f)==342);
    fclose(f);
    for(int i=0;i<1024;i++){
        xid=get32(buf[0]+46);lease=addr=server=0;
        assert(request(0)==342 && eq(tx,buf[0],342));
        deliver(buf[1],342,SINGLE|0x02040000);assert(dhcp(342,0));
        assert(request(1)==342 && eq(tx,buf[2],342));
        deliver(buf[3],342,SINGLE|0x02040000);assert(dhcp(342,1));
        assert(lease==43200&&addr==0xc0a801df);
    }
    assert(!rd&&frames==2048&&!dropped);
    deliver(buf[3],342,0x10000000);deliver(buf[3],342,SINGLE|0x00200000);
    assert(dropped==2);
    for(unsigned i=0;i<NR;i++){
        assert(ring->r[i].buf==(UINTN)payload(i));
        assert(ring->r[i].flags==(OWN|RX_BYTES|(i==NR-1?END:0)));
    }
    assert((UINTN)registers<=0xffffffffu-0x3e);
    bar=(UINT32)(UINTN)registers;
    unsigned pending=rd;
    UINT32 owned=ring->r[rd].flags;
    memset(rx,0xa5,sizeof(rx));
    assert(!receive()&&rd==pending&&ring->r[rd].flags==owned&&rx[0]==0xa5);
    // Back-to-back completions with different destinations. No extra frame
    // may be consumed or retried on the basis of its destination address.
    UINT8 pkt[1514];
    for(unsigned i=0;i<NR;i++){
        memset(pkt,i,sizeof(pkt));
        if(i%3==0)cp(pkt,mac,6);
        if(i%3==1)cp(pkt,broadcast,6);
        if(i%3==2)pkt[0]=1;
        UINTN size=i%2?sizeof(pkt):60;
        rx[size]=0xa5;
        deliver(pkt,size,SINGLE);
        assert(rx[size]==0xa5);
    }
    assert(rd==pending&&frames==2048+2+NR&&dropped==2);
    puts("PASS: DHCP, 9 RX ring wraps, ownership, bad descriptors and mixed destinations");
    return 0;
}
