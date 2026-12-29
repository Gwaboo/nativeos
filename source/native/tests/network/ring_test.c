// Offline descriptor simulation. Only the in-memory register fixture is used.
#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "native.c"
#include "nic.h"
static Area simulated __attribute__((aligned(4096)));
static UINT16 registers[32];

static UINT8 *deliver(const UINT8 *pkt,UINTN size,UINT32 flags){
    assert(size<=1514);
    unsigned i=rd;
    UINT8 *p=NULL;
    assert(!rx_held&&(ring->r[i].flags&OWN));
    assert(ring->r[i].buf==(UINTN)ring->in[i]);
    cp(ring->in[i],pkt,size);
    ring->r[i].flags=(ring->r[i].flags&END)|flags|(size+4);
    UINTN n=receive(&p);
    assert(n==((flags&SINGLE)==SINGLE && !(flags&0x00200000)?size:0));
    if(n){
        assert(rx_held&&p==ring->in[i]&&eq(p,pkt,n));
        UINT8 *other;
        assert(!receive(&other)&&!other&&rd==i&&!(ring->r[i].flags&OWN));
    }else assert(!p&&!rx_held);
    return p;
}
static void release_check(void){
    unsigned i=rd;
    assert(rx_held);
    release_rx();release_rx();
    assert(!rx_held&&rd==(i+1)%NR);
    assert(ring->r[i].flags==(OWN|RX_BYTES|(i==NR-1?END:0)));
    assert(ring->r[i].buf==(UINTN)ring->in[i]);
}
static void unique_slots(void){
    unsigned seen[NR+NT]={0};
    for(unsigned i=0;i<NR+NT;i++){
        UINT8 *p=i<NR?ring->in[i]:ring->out[i-NR];
        UINTN offset=(UINTN)p-(UINTN)ring->slots;
        assert(offset%2048==256&&offset/2048<NR+NT&&!seen[offset/2048]++);
    }
}
int main(int argc,char **argv){
    test_nic();
    assert(argc==2&&cache_supported());
    FILE *f=fopen(argv[1],"rb");assert(f);
    uint32_t h[6];assert(fread(h,4,6,f)==6&&h[0]==0xa1b2c3d4&&h[5]==1);
    assert((UINTN)registers<=0xffffffffu-0x3e);
    bar=(UINT32)(UINTN)registers;
    ring=&simulated;
    ring_init();assert(flush_lines==NR*24);
    UINT8 *p;
    assert(!receive(&p)&&!p&&!rd);
    deliver(rx,60,SINGLE);release_check();
    assert(flush_lines==NR*24+25);
    dma_coherent=1;flush_lines=frames=0;
    ring_init();unique_slots();
    hz=1000000;msi_live=1;
    R16(0x3e)=0xffff;
    assert(!link_changed()&&!overflows);
    assert(ether_delay(1000000)==100000&&ether_delay(45)==45);
    R16(0x3e)=RTL_RX_LINK;
    assert(ether_delay(1000000)==0);
    // The simulated register retains the W1C write for inspection.
    R16(0x3e)=0x71;
    assert(link_changed()&&R16(0x3e)==0x71&&overflows==1);
    assert(!receive(&p)&&overflows==1);
    ring->r[rd].flags=SINGLE|64;
    R16(0x3e)=0x71;
    assert(link_changed()&&R16(0x3e)==0x20&&overflows==1);
    R16(0x3e)=0x51;
    assert(!link_changed()&&R16(0x3e)==0x51&&overflows==1);
    puts("PASS shared link and empty-ring acknowledgement, deferred RX with queued data");
    R16(0x3e)=0;
    ring->t[wr].flags=OWN;
    assert(!lab_tx()&&tx_blocked&&R16(0x3c)==(RTL_RX_LINK|RTL_TX));
    assert(tcp_retry(0)==100&&ether_delay(500)==100&&ether_delay(10)==10);
    assert(!rx_held&&!rd&&!wr);
    ring->t[wr].flags=0;
    assert(!ether_delay(500)&&lab_tx()==ring->out[wr]+14&&!tx_blocked&&R16(0x3c)==RTL_RX_LINK);
    assert(!tcp_retry(0)&&!ether_delay(500));
    msi_live=0;ring->t[wr].flags=OWN;
    assert(!tx_credit()&&ether_delay(500)==100&&R16(0x3c)==RTL_RX_LINK);
    ring->t[wr].flags=0;assert(tx_credit()&&!tx_blocked);
    ring_init();
    puts("PASS TX credit wake, pending RX retained, interrupt mask restore and timed recovery");
    UINT8 buf[4][342];
    for(int i=0;i<4;i++)assert(fread(h,4,4,f)==4&&h[2]==342&&fread(buf[i],1,342,f)==342);
    fclose(f);
    for(int i=0;i<1024;i++){
        xid=get32(buf[0]+46);lease=addr=server=0;
        assert(request(tx_buffer(),0)==342&&eq(ring->out[wr],buf[0],342));
        assert(dhcp(deliver(buf[1],342,SINGLE|0x02040000),342,0));release_check();
        assert(request(tx_buffer(),1)==342&&eq(ring->out[wr],buf[2],342));
        assert(dhcp(deliver(buf[3],342,SINGLE|0x02040000),342,1));release_check();
        assert(lease==43200&&addr==0xc0a801df);
    }
    assert(!rd&&frames==2048&&!dropped);
    deliver(buf[3],342,0x10000000);deliver(buf[3],342,SINGLE|0x00200000);
    assert(dropped==2);
    for(unsigned i=0;i<4*NR;i++){
        UINTN n=i%2?1514:42;
        memset(rx,i,n);
        unsigned r=rd,t=wr;
        UINT8 *packet=deliver(rx,n,SINGLE);
        UINT8 *spare=ring->out[t];
        ring->t[t].flags|=OWN;
        assert(!tx_buffer()&&!send_reply(n)&&spare==ring->out[t]&&ring->in[r]==packet);
        ring->t[t].flags&=~OWN;
        assert(!send_reply(1515)&&send_reply(n));
        assert(ring->out[t]==packet&&ring->t[t].buf==(UINTN)packet&&ring->in[r]==spare);
        assert(ring->t[t].flags==(OWN|SINGLE|(t==NT-1?END:0)|(n<60?60:n)));
        assert(eq(packet,rx,n));
        for(unsigned j=n;j<60;j++)assert(!packet[j]);
        release_check();
        if(!wr)unique_slots();
    }
    assert(!flush_lines&&swaps==4*NR&&sent==swaps);
    puts("PASS coherent and explicit DMA, single borrow, busy TX, buffer swaps, padding and wrap");
    return 0;
}
