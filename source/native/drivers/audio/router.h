// One selection per direction. The old owner stops before a selection
// changes. An input is never left open when the Sound page closes.
static int sound_stop(unsigned in){
    if(!sound_active(in))return 1;
    XSlot *usb=sound_usb(in);
    return usb?ua_stop(usb,in):ha_stop(in);
}
static void sound_action(unsigned action,unsigned in,unsigned value){
    if(action==SOUND_CLOSE){
        sound_stop(1);sound.channels[1].muted=1;return;
    }
    if(in>1)return;
    if(!hd.started&&hd.dev&&!hd.fault)ha_init();
    SoundChannel *c=&sound.channels[in];
    if(!c->count)return;
    if(action==SOUND_OPEN){
        if(sound_usb(in))sound.status="USB audio   /   48 kHz PCM";
        return;
    }
    if(action==SOUND_VOLUME){
        c->level=value>100?100:value;
        if(!in){if(!sound_stop(0))goto failed;return;}
    }
    if(action==SOUND_MUTE)c->muted=!c->muted;
    if(!sound_stop(in))goto failed;
    if(action==SOUND_SELECT){
        c->selected=(c->selected+1)%c->count;
        sound.status=sound_usb(in)?"USB audio   /   48 kHz PCM":"HD Audio   /   48 kHz stereo";
    }
    if(!c->muted&&c->level&&(in||action==SOUND_PREVIEW)){
        XSlot *usb=sound_usb(in);
        if(!(usb?ua_start(usb,in):ha_start(in)))goto failed;
    }
    return;
failed:
    if(in)c->muted=1;
    sound.status="Audio stream unavailable";
}
static void audio_service(void){
    ha_service();
    for(unsigned in=0;in<2;in++){
        XSlot *s=sound_usb(in);
        if(!s||!sound_active(in)||s->retiring)continue;
        UsbPcm *a=s->audio->stream+in;
        if(!a->finished&&ticks()<a->deadline)continue;
        int failed=a->error||!a->finished;
        if(!sound_stop(in)||failed){
            sound.status="USB audio transfer failed";
            if(in)sound.channels[1].muted=1;
        }
    }
}
static UINT64 audio_delay(UINT64 now,UINT64 delay){
    if(hd.stopping)return 0;
    if(ha_active())delay=ha_delay(now,delay);
    for(unsigned in=0;in<2;in++){
        XSlot *s=sound_usb(in);
        if(!s||!sound_active(in)||s->retiring)continue;
        UsbPcm *a=s->audio->stream+in;
        if(a->finished)return 0;
        delay=remaining(now,delay,a->deadline);
    }
    return delay;
}
static void audio_quiesce(void){
    for(unsigned in=0;in<2;in++)if(sound_usb(in))sound_stop(in);
    ha_quiesce();
}
