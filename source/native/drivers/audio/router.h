// One selection per direction. The old owner stops before a selection
// changes. An input is never left open when the Sound page closes.
#include "ui/adapters/sound_store.h"
static int sound_stop(unsigned in){
    if(!sound_active(in))return 1;
    XSlot *usb=sound_usb(in);
    return usb?ua_stream(usb,in,0):ha_stop(in);
}
// Return true only for a successful change that should be persisted.
static int sound_change(unsigned action,unsigned in,unsigned value){
    if(action==SOUND_CLOSE){
        sound_stop(1);sound.channels[1].muted=1;return 0;
    }
    if(in>1)return 0;
    if(!hd.started&&hd.dev&&!hd.fault)ha_initialize();
    if(sound_pending)sound_restore();
    SoundChannel *c=&sound.channels[in];
    if(!c->count)return 0;
    if(action==SOUND_OPEN){
        if(sound_usb(in))sound.status="USB audio   /   48 kHz PCM";
        return 0;
    }
    if(!sound_stop(in)||!c->count)goto failed;
    if(action==SOUND_VOLUME)c->level=value>100?100:value;
    if(action==SOUND_MUTE)c->muted=!c->muted;
    if(action==SOUND_SELECT){
        c->selected=(c->selected+1)%c->count;
        sound.status=sound_usb(in)?"USB audio   /   48 kHz PCM":"HD Audio   /   48 kHz stereo";
    }
    if(!c->muted&&c->level&&(in||action==SOUND_PREVIEW)){
        // Do not start DMA unless its completion can retire asynchronously.
        if(!task_prepare(&audio_task,IO_STACK_PAGES))goto failed;
        XSlot *usb=sound_usb(in);
        if(!(usb?ua_stream(usb,in,1):ha_start(in)))goto failed;
    }
    return action==SOUND_SELECT||action==SOUND_VOLUME||(!in&&action==SOUND_MUTE);
failed:
    if(in)c->muted=1;
    sound.status="Audio stream unavailable";
    return 0;
}
static void sound_action(unsigned action,unsigned in,unsigned value){
    io_lock(&audio_control);
    int changed=!audio_closing&&sound_change(action,in,value)&&sound_remember(in);
    if(sound_pending)sound_restore();
    io_unlock(&audio_control);
    if(changed)save_sound();
}
// Completion drops RUN immediately. The route and endpoint teardown can
// then park without delaying the dispatcher or a different controller.
static void audio_retire(void){
    io_lock(&audio_control);
    if(audio_closing)goto done;
    if(hd.stopping&1)ha_stop(0);
    if(hd.stopping&2)ha_stop(1);
    for(unsigned in=0;in<2;in++){
        XSlot *s=sound_usb(in);
        if(!s||!sound_active(in)||s->retiring)continue;
        UsbPcm *a=s->audio->stream+in;
        if(!a->finished&&!channel_expired(ua_channel(a),ticks()))continue;
        int failed=a->error||!a->finished;
        if(!sound_stop(in)||failed){
            sound.status="USB audio transfer failed";
            if(in)sound.channels[1].muted=1;
        }
    }
done:
    if(sound_pending)sound_restore();
    io_unlock(&audio_control);
}
static UINT64 audio_delay(UINT64 now,UINT64 delay){
    if(audio_busy())return delay;
    if(hd.stopping)return 0;
    if(ha_active())delay=ha_delay(now,delay);
    Engine turn={now,delay};
    for(unsigned in=0;in<2;in++){
        XSlot *s=sound_usb(in);
        if(!s||!sound_active(in)||s->retiring)continue;
        UsbPcm *a=s->audio->stream+in;
        if(a->finished)return 0;
        channel_due(ua_channel(a),&turn);
    }
    return turn.delay;
}
static void audio_service(void){
    if(!(sound.playing||sound.listening)||audio_busy())return;
    UINT64 now=ticks();
    if(ha_active())ha_progress(now);
    if(!audio_delay(now,1))task_start(&audio_task,&hd,audio_retire);
}
static void audio_quiesce(void){
    audio_closing=1;
    io_lock(&audio_control);
    for(unsigned in=0;in<2;in++)if(sound_usb(in))sound_stop(in);
    ha_quiesce();
    io_unlock(&audio_control);
}
