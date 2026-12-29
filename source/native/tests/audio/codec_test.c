// Reuse the analog graph seen on the Dell without accessing PCI or the mic.
#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "native.c"
static unsigned slices;
static void codec_turn(void *owner){
    assert(owner==&hd&&audio_busy());
    slices++;
}
int main(void){
    static HDCodec codec;
    hd.codec=&codec;
    HDNode *n=codec.node;
    n[8]=(HDNode){.caps=0x10051b,.count=1,.link={0x23}};
    n[0x23]=(HDNode){.caps=0x20010b,.count=7,.link={0x18,0x19,0x1a,0x1b,0x1d,0xb,0x12}};
    n[0x19]=n[0x1a]=(HDNode){.caps=0x40048b,.config=0x411111f0,.pin=0x3724};
    ha_ports(2,0x24,10,"Microphone");
    assert(!codec.ports[1]);
    codec.combo=1;
    ha_ports(2,0x24,10,"Microphone");
    assert(codec.ports[1]==2&&sound.channels[1].muted);
    for(unsigned i=0;i<2;i++){
        HDRoute *r=&codec.routes[1][i];
        assert(r->count==3&&r->node[0]==8&&r->node[2]==0x19+i&&r->sel[1]==1+i);
    }
    n[0x23].link[0]=0x23;n[0x23].count=1;
    HDRoute r={0};unsigned budget=100;
    assert(!ha_path(&r,8,0x19,0,&budget));
    static int16_t samples[16384];
    static int16_t sliced[16384];
    io_lock(&audio_control);
    io_checkpoint=codec_turn;
    hd.stopping=1;
    assert(audio_delay(0,123)==123);
    int prev=-1;
    for(unsigned v=0;v<=100;v+=10){
        pcm_ping(samples,0,PCM_FRAMES,2,v);
        slices=0;
        ha_output(sliced,v);
        assert(slices==PCM_FRAMES/HA_SLICE-1);
        assert(!memcmp(samples,sliced,sizeof samples));
        for(int i=0;i<16384;i+=4096)assert(ha_peak(samples+i)==pcm_peak(samples+i,4096));
        int peak=0;
        for(unsigned i=0;i<16384;i+=2){
            assert(samples[i]==samples[i+1]);
            int mag=samples[i]<0?-samples[i]:samples[i];
            if(mag>peak)peak=mag;
        }
        assert(peak>prev&&peak<=16384&&(v||!peak));
        assert(!samples[0]&&!samples[16383]);prev=peak;
    }
    io_checkpoint=NULL;
    io_unlock(&audio_control);
    assert(!audio_busy()&&!audio_delay(0,123));
    hd.stopping=0;
    sliced[4095]=INT16_MIN;
    assert(ha_peak(sliced)==100);
    puts("PASS sliced HDA playback and peak match full buffers, full-scale last sample");
    puts("PASS Dell mic selectors, cycle rejection, stereo envelope and volume scaling");
}
