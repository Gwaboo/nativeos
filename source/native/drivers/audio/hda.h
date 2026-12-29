#include "control.h"
#include "codec.h"
#include "stream.h"
static void audio_probe(void){
    for(unsigned i=0;i<device_count;i++){
        Device *d=devices+i;
        if((d->class_rev>>8)!=0x040300)continue;
        if(d->id!=0xa2f08086&&d->id!=0x26688086&&d->id!=0x293e8086)continue;
        hd.dev=d;sound.status="HD Audio detected";return;
    }
}
static int ha_init(void){
    if(hd.started)return !hd.fault;
    if(!hd.dev||hd.fault)return 0;
    hd.regs=device_mapping(hd.dev,0,4096,1);
    if(!hd.regs||!policy.root){sound.status="Audio registers unavailable";return 0;}
    unsigned cap=HA16(0);
    if(cap==65535||!(cap&0xf000)){sound.status="No playback streams";return 0;}
    hd.stream[0]=(cap>>8)&15;
    if((HA8(0x4c)&2)||(HA8(0x5c)&2)){sound.status="Controller in use";return 0;}
    for(unsigned i=0;i<hd.stream[0]+(cap>>12);i++)
        if(HA8(128+32*i)&2){sound.status="Stream busy";return 0;}
    HA32(0x20)=0;
    HA32(8)&=~1u;if(!ha_wait(8,1,0))goto failed;
    waitms(1);HA32(8)|=1;if(!ha_wait(8,1,1))goto failed;
    waitms(2);
    UINT32 mask=HA16(14)&0x7fff;
    if(!mask){sound.status="No codec found";return 0;}
    hd.codec=(void *)(UINTN)pages_get((sizeof(HDCodec)+4095)/4096,0);
    if(!hd.codec)goto failed;
    hd.deadline=ticks()+hz/4;
    int found=ha_discover(mask);
    hd.deadline=0;
    if(!found){sound.status="No supported analog path";hd.fault=1;return 0;}
    if(!hd.stream[0])sound.channels[1].count=0;
    hd.dma=(void *)(UINTN)pages_get(HA_PAGES,1);
    if(!hd.dma||!cache_dma(hd.dma,HA_PAGES*4096))goto failed;
    zero(hd.dma,HA_PAGES*4096);
    pci_write16(hd.dev->key,4,pci_read(hd.dev->key,4)|6);
    if((pci_read(hd.dev->key,4)&6)!=6)goto failed;
    if(clock_ready)hd.irq=device_vector(hd.dev,VECTOR_AUDIO);
    if(hd.irq)unmask_device_vector(hd.dev,hd.irq);
    hd.started=1;
    sound.status=hd.irq?"48 kHz stereo   /   DMA + MSI":"48 kHz stereo   /   DMA + timer";
    return 1;
failed:
    hd.fault=1;sound.status="HD Audio initialization failed";return 0;
}
static void sound_action(unsigned action,unsigned in,unsigned value){
    if(action==SOUND_CLOSE){
        if(sound.listening)ha_stop(1);
        sound.channels[1].muted=1;return;
    }
    if(in>1||!ha_init()||action==SOUND_OPEN)return;
    SoundChannel *c=&sound.channels[in];
    if(!c->count)return;
    if(action==SOUND_VOLUME){
        c->level=value>100?100:value;
        if(!in){if(sound.playing)ha_stop(0);return;}
    }
    if(action==SOUND_MUTE)c->muted=!c->muted;
    if((in?sound.listening:sound.playing)&&!ha_stop(in))goto failed;
    if(action==SOUND_SELECT)c->selected=(c->selected+1)%c->count;
    if(!c->muted&&c->level&&(in||action==SOUND_PREVIEW))
        if(!ha_start(in))goto failed;
    return;
failed:
    if(in)c->muted=1;
    sound.status="Audio stream unavailable";
}
#undef HA8
#undef HA16
#undef HA32
