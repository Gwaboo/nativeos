// Both channels share hit testing, painting and capture. Only the output
// slider previews, and only once on release.
#include "drivers/audio/control.h"
static int sound_focus;
static Bounds level_bar(Bounds b,int input){
    return (Bounds){b.x+8,b.y+40+input*110,b.w-96,24};
}
static Button sound_pick(int i){return (Button){114,i*110,199};}
static Button sound_mute(int i){return (Button){-112,i*110,112};}
static void sound_drag(int x,int release){
    Bounds b=settings_body(desk.windows[APP_SETTINGS].b);
    Bounds t=level_bar(b,sound_focus);
    unsigned level=(clamp_value(x-t.x,0,t.w)*100+t.w/2)/t.w;
    if(level!=sound.channels[sound_focus].level){
        if(!sound_focus)sound_action(SOUND_VOLUME,sound_focus,level);
        else sound.channels[1].level=level;
    }
    if(release){
        if(sound_focus)sound_action(SOUND_VOLUME,1,level);
        else sound_action(SOUND_PREVIEW,0,0);
    }
}
static void sound_click(Bounds b,int x,int y){
    for(int i=0;i<2;i++){
        if(!sound.channels[i].count)continue;
        if(contains(button_rect(b,sound_pick(i)),x,y)){
            sound_focus=i;sound_action(SOUND_SELECT,i,0);return;
        }
        if(contains(button_rect(b,sound_mute(i)),x,y)){
            sound_focus=i;sound_action(SOUND_MUTE,i,0);return;
        }
        Bounds t=level_bar(b,i);
        if(hit(x,y,t.x-7,t.y,t.w+15,t.h)){
            sound_focus=i;desk.drag=DRAG_LEVEL;sound_drag(x,0);return;
        }
    }
}
static void sound_key(int key,int mods){
    if((key==HID_I||key==HID_O))sound_focus=key==HID_I;
    int i=sound_focus;
    if(!sound.channels[i].count)return;
    if(key==HID_LEFT||key==HID_RIGHT){
        int level=(int)sound.channels[i].level+(key==HID_RIGHT?5:-5);
        sound_action(SOUND_VOLUME,i,clamp_value(level,0,100));
        if(!i&&!(mods&KEY_REPEAT))sound_action(SOUND_PREVIEW,0,0);
    }else if(!(mods&KEY_REPEAT)){
        if(key==HID_M)sound_action(SOUND_MUTE,i,0);
        if(key==HID_ENTER||key==HID_KP_ENTER)sound_action(SOUND_SELECT,i,0);
        if(key==HID_SPACE&&!i)sound_action(SOUND_PREVIEW,0,0);
    }
}
static int draw_sound(Bounds b){
    for(int i=body_row;i<2;i++){
        SoundChannel *c=&sound.channels[i];
        int y=b.y+110*i,end=b.x+b.w;
        label(b.x,y+19,b.x+112,17,i==sound_focus?DESK_ACCENT:FG,i?"Input":"Output");
        if(!c->count){label(b.x+124,y+19,end,16,DESK_DIM,"Unavailable");continue;}
        char v[52];
        char *p=append_text(v,c->ports[c->selected].label);
        if(c->count>1)number(append_text(number(append_text(p,"  "),c->selected+1),"/"),c->count);
        paint_button(b,sound_pick(i),v,0);
        paint_button(b,sound_mute(i),c->muted?"Unmute":"Mute",c->muted);
        Bounds t=level_bar(b,i);
        int pos=t.w*c->level/100;
        unsigned ink=c->muted?DESK_DIM:BLUE;
        box(t.x,t.y+10,t.w,4,DESK_EDGE);if(pos)box(t.x,t.y+10,pos,4,ink);
        dot(t.x+pos,t.y+12,7,ink);
        append_text(number(v,c->level),"%");
        label(end-64,t.y+18,end,17,ink,v);
        if(i&&sound.listening){
            box(t.x,t.y+30,t.w,3,DESK_EDGE);
            if(sound.peak)box(t.x,t.y+30,t.w*sound.peak/100,3,GREEN);
        }
        if(body_pause(i+1))return 0;
    }
    label(b.x,b.y+220,b.x+b.w,16,DESK_DIM,sound.status);
    return 1;
}
