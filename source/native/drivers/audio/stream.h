// One 48 kHz, 16-bit stereo stream in each direction. Reuse the DMA
// allocation until reset, even after a device timeout.
enum { HA_PAGES=14, HA_OUT=4096, HA_SILENCE=9*4096, HA_IN=10*4096 };
static unsigned ha_sd(unsigned in){return 128+32*hd.stream[in];}
static int ha_stop(unsigned in){
    unsigned off=ha_sd(in);
    HA32(0x20)&=~(1u<<hd.stream[in]);
    HA8(off)=0;
    if(!ha_wait(off,2,0)){hd.fault=1;return 0;}
    HA8(off+3)=0x1c;
    if(in){
        sound.listening=0;sound.peak=0;
        zero(hd.dma+HA_IN,16384);
    }else sound.playing=0;
    ha_route(in,0);
    return !hd.fault;
}
static void ha_descriptor(UINT32 *p,UINT8 *addr,unsigned bytes,int irq){
    p[0]=(UINTN)addr;p[1]=0;p[2]=bytes;p[3]=irq;
}
// A short original notification ping. Integer phase and a decaying envelope.
// No PCM assets or floating-point state. The last sample fades to zero.
static void ha_ping(int16_t *dst,unsigned volume){
    unsigned phase=0;
    for(int i=0;i<8192;i++){
        phase+=871;
        int x=(phase&32767)-16384;
        int y=(16384*16384-x*x)>>14;
        if(phase&32768)y=-y;
        int env=i<192?i*40:8191-i;
        int sample=(((y*env)>>13)*(int)(volume*volume))/10000;
        dst[i*2]=dst[i*2+1]=(int16_t)sample;
    }
}
static int ha_start(unsigned in){
    SoundChannel *ch=&sound.channels[in];
    if(!ch->count||ch->muted||!ch->level||hd.fault||!hd.started)return 0;
    if((in?sound.listening:sound.playing)&&!ha_stop(in))return 0;
    unsigned off=ha_sd(in);
    HA8(off)=1;if(!ha_wait(off,1,1))return 0;
    HA8(off)=0;if(!ha_wait(off,1,0))return 0;
    UINT32 *bdl=(void *)(hd.dma+in*512);
    if(in){
        for(unsigned i=0;i<2;i++)ha_descriptor(bdl+4*i,hd.dma+HA_IN+8192*i,8192,1);
    }else{
        ha_ping((int16_t*)(hd.dma+HA_OUT),ch->level);
        for(unsigned i=0;i<8;i++)ha_descriptor(bdl+4*i,hd.dma+HA_OUT+4096*i,4096,i==7);
        // Silent tail gives the event loop time to stop before wraparound.
        for(unsigned i=8;i<32;i++)ha_descriptor(bdl+4*i,hd.dma+HA_SILENCE,4096,0);
    }
    ha_route(in,1);
    if(hd.fault)return 0;
    HA32(off+24)=(UINTN)bdl;HA32(off+28)=0;
    HA32(off+8)=in?16384:131072;
    HA16(off+12)=in?1:31;
    HA16(off+18)=HD_FORMAT;
    HA8(off+2)=(in+1)<<4;
    HA8(off+3)=0x1c;
    if(hd.irq)HA32(0x20)|=0x80000000u|(1u<<hd.stream[in]);
    fence();
    HA8(off)=hd.irq?0x1e:2;
    if(!ha_wait(off,2,2)){ha_stop(in);return 0;}
    if(in)sound.listening=1;
    else{sound.playing=1;hd.end=ticks()+hz/4;}
    hd.next=ticks()+hz/50;
    return 1;
}
static void audio_service(void){
    if(!sound.playing&&!sound.listening)return;
    UINT64 now=ticks();
    if(audio_irqs==hd.seen&&now<hd.next)return;
    hd.seen=audio_irqs;hd.next=now+hz/50;
    for(unsigned in=0;in<2;in++){
        if(!(in?sound.listening:sound.playing))continue;
        unsigned off=ha_sd(in),status=HA8(off+3)&0x1c,pos=HA32(off+4);
        if(status)HA8(off+3)=status;
        if(status&0x18){
            ha_stop(in);sound.status="Audio DMA error";
            if(in)sound.channels[1].muted=1;
        }else if(!in){
            if((status&4)||pos>=32768||now>=hd.end){
                if((status&4)||pos>=32768)hd.complete++;
                else sound.status="Output timeout";
                ha_stop(0);
            }
        }else if(status&4){
            // Inspect the completed half only. Nothing is sent or saved.
            volatile int16_t *data=(void *)(hd.dma+HA_IN+(pos>=8192?0:8192));
            unsigned peak=0;hd.captures++;
            for(unsigned j=0;j<4096;j++){
                int v=data[j];unsigned mag=v<0?-v:v;
                if(mag>peak)peak=mag;
            }
            sound.peak=peak*100/32768;
        }
    }
}
static UINT64 audio_delay(UINT64 now,UINT64 delay){
    if(!sound.playing&&!sound.listening)return delay;
    if(audio_irqs!=hd.seen||now>=hd.next)return 0;
    return hd.next-now<delay?hd.next-now:delay;
}
static void audio_quiesce(void){
    if(!hd.started)return;
    if(sound.listening)ha_stop(1);
    if(sound.playing)ha_stop(0);
    HA32(0x20)=0;
}
