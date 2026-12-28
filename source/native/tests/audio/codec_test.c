// Reuse the analog graph seen on the Dell without accessing PCI or the mic.
#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "native.c"
int main(void){
    static HDCodec codec;
    hd.codec=&codec;
    HDNode *n=codec.node;
    n[8]=(HDNode){.caps=0x10051b,.count=1,.link={0x23}};
    n[0x23]=(HDNode){.caps=0x20010b,.count=7,.link={0x18,0x19,0x1a,0x1b,0x1d,0xb,0x12}};
    n[0x19]=n[0x1a]=(HDNode){.caps=0x40048b,.config=0x411111f0,.pin=0x3724};
    SoundChannel *in=&sound.channels[1];
    ha_ports(2,0x24,10,"Microphone");
    assert(!in->count);
    codec.combo=1;
    ha_ports(2,0x24,10,"Microphone");
    assert(in->count==2&&in->muted);
    for(unsigned i=0;i<2;i++){
        HDRoute *r=&codec.routes[1][i];
        assert(r->count==3&&r->node[0]==8&&r->node[2]==0x19+i&&r->sel[1]==1+i);
    }
    n[0x23].link[0]=0x23;n[0x23].count=1;
    HDRoute r={0};unsigned budget=100;
    assert(!ha_path(&r,8,0x19,0,&budget));
    static int16_t samples[16384];
    int prev=-1;
    for(unsigned v=0;v<=100;v+=10){
        ha_ping(samples,v);
        int peak=0;
        for(unsigned i=0;i<16384;i+=2){
            assert(samples[i]==samples[i+1]);
            int mag=samples[i]<0?-samples[i]:samples[i];
            if(mag>peak)peak=mag;
        }
        assert(peak>prev&&peak<=16384&&(v||!peak));
        assert(!samples[0]&&!samples[16383]);prev=peak;
    }
    puts("PASS Dell mic selectors, cycle rejection, stereo envelope and volume scaling");
}
