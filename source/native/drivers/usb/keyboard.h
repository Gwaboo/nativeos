// USB HID boot reports carry the GUI keys only in the modifier byte.
// Keep tap tracking local to each keyboard. A shortcut cancels the tap
// even when its regular key is released before the modifier.
typedef struct {
    unsigned char held[6],mods,gui_tap,repeat;
    uint64_t due;
} BootKeyboard;

enum { KEY_REPEAT=256 };
static int repeatable(unsigned k){
    return (k>=4&&k<=39)||k==42||(k>=44&&k<=56)||(k>=74&&k<=87)||
           (k>=89&&k<=100)||k==103;
}
static void keyboard_tick(BootKeyboard *kb,uint64_t now,uint64_t rate){
    if(!kb->due||now<kb->due)return;
    desktop_key(kb->repeat,kb->mods|KEY_REPEAT);
    kb->due=now+rate/30;
}
static unsigned keyboard_report(BootKeyboard *kb,const unsigned char data[8],uint64_t now,uint64_t rate){
    unsigned mods=data[0],gui=mods&0x88,actions=0;
    int busy=0,previous=0,held=0;
    // A rollover report has no reliable key array. Preserve held keys
    // until a valid report so recovery cannot synthesize a second press.
    for(unsigned j=2;j<8;j++)if(data[j]&&data[j]<4){
        kb->due=kb->gui_tap=0;kb->mods=mods;return 0;
    }
    for(unsigned j=0;j<6;j++){
        busy|=data[j+2];
        previous|=kb->held[j];
        if(data[j+2]==kb->repeat)held=1;
    }
    if(!gui){
        if(kb->gui_tap&&!busy&&!mods){
            desktop_key(kb->gui_tap==8?0xe3:0xe7,0);
            actions++;
        }
        kb->gui_tap=0;
    }else if(busy||previous||mods!=gui||gui==0x88){
        kb->gui_tap=0;
    }else if(!kb->mods){
        kb->gui_tap=gui;
    }else if(kb->mods!=mods){
        kb->gui_tap=0;
    }
    if(!held||(mods&0xdd))kb->due=0;
    kb->mods=mods;
    for(unsigned j=2;j<8;j++){
        unsigned k=data[j],seen=0;
        for(unsigned t=0;t<6;t++)if(k==kb->held[t])seen=1;
        for(unsigned t=2;t<j;t++)if(k==data[t])seen=1;
        if(k>=4&&k<0xe0&&!seen){
            kb->repeat=k;
            kb->due=repeatable(k)&&!(mods&0xdd)?now+rate*2/5:0;
            desktop_key(k,mods);actions++;
        }
    }
    for(unsigned j=0;j<6;j++)kb->held[j]=data[j+2];
    return actions;
}
