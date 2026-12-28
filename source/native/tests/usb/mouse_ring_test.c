// Drive real completion handling with RAM-backed ring and doorbell registers.
#include <assert.h>
#include <stdio.h>
#include "native.c"
static UINT32 doorbell[4];
static XTrb rx[256],keys[256];
static UINT8 page[4096] __attribute__((aligned(4096)));

int main(void){
    xc.db=(UINT8 *)doorbell;xc.used=1;
    screen.width=desktop_view.w=1600;screen.height=desktop_view.h=900;
    hz=3000000000ULL;
    XSlot slot={0},*s=&slot;xc.slots_used=&s;
    s->cls=3;s->protocol=3;s->slot=1;s->ready=1;
    s->data=page;s->mouse=(void *)(page+MOUSE_STATE);
    s->rx=(XRing){rx,0,1};s->tx=(XRing){keys,0,1};
    s->in=3;s->packet=8;
    MouseInput *m=s->mouse;
    mouse_start(s,(UsbInterface){.in=5,.bytes=64,.interval=0});
    assert(doorbell[1]==5&&m->depth==8&&m->interval_us==125);
    xinput_post(s);
    assert(doorbell[1]==3&&keys[0][0]==(UINT32)(UINTN)(page+KEY_DATA));
    UINT64 kb=s->pending;
    for(unsigned i=0;i<8000;i++){
        unsigned j=i%8;
        UINT64 p=m->posted[j];
        assert(p==(UINTN)rx[i%255]);
        assert(rx[i%255][0]==(UINT32)(UINTN)(page+64*j));
        assert(rx[i%255][2]==64);
        page[64*j+1]=(i&1)?255:1;
        xinput_event(p,1,13,61);
        assert(m->posted[j]!=p&&s->pending==kb);
    }
    mouse_rates(m->sample+hz);
    assert(m->rate==8000&&m->reports==8000&&!m->rejected);
    assert(panel.mx==800&&panel.my==450&&!desk.drops);
    mouse_rates(m->sample+hz);assert(!m->rate);
    xinput_event(m->posted[0],1,13,62);assert(m->rejected==1);
    page[KEY_DATA+2]=HID_A;
    xinput_event(kb,1,1,0);assert(s->keys==1&&s->pending!=kb);
    s->retiring=1;
    UINT64 last=m->posted[1];xinput_event(last,1,1,0);
    assert(m->posted[1]==last&&m->reports==8000);
    puts("PASS 8000 simulated mouse completions, ring wrap, separate keyboard DMA, rate and disconnect");
}
