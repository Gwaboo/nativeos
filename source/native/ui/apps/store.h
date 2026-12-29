// The catalogue and installed generations may change through SSH. Capture
// a coherent view once per frame. Only input actions perform store I/O.
static struct {
    unsigned installed[3],available[3];
    const char *profile;
    char status[97];
} store_view;
static int store_selected;
static void store_snapshot(void){
#ifdef NATIVE_ELAPSED_HOST_H
    if(!shown(APP_STORE))return;
    for(unsigned i=0;i<3;i++){
        store_view.installed[i]=store_installed(i);
        store_view.available[i]=store_available(i);
    }
    copy_text(store_view.status,sizeof store_view.status,store_status?store_status:"");
#ifdef NATIVE_AUDIO_PROFILE_H
    store_view.profile=ha_profile_status();
#endif
#endif
}
enum { STORE_ROW=83 };
static Bounds store_button(Bounds b,int i,int op){
    if(op==4)return (Bounds){b.x+b.w-240,b.y+APP_TOP+14,110,BUTTON_H};
    if(op==3)return (Bounds){b.x+b.w-121,b.y+APP_TOP+14,97,BUTTON_H};
    return (Bounds){b.x+b.w-327+op*101,b.y+APP_TOP+98+STORE_ROW*i,92,BUTTON_H};
}
static int store_enabled(int i,int op){
    unsigned have=store_view.installed[i],next=store_view.available[i];
    if(op==0)return i!=1||have;
    if(op==1)return next>have;
    if(op==2)return have!=0;
    return 1;
}
static void store_choose(int i,int op){
#ifdef NATIVE_ELAPSED_HOST_H
    if(desk.borrowed)return;
    // Several commands can arrive in the same keyboard report before a
    // frame has presented the results of the preceding install or removal.
    store_snapshot();
    if(!store_enabled(i,op))return;
    if(op==0){
        if(!i)nav_open(GO_ELAPSED);
        else if(i==2)nav_open(GO_SETTINGS+SEC_SOUND);
        else{
            unsigned length=0;
            const unsigned char *sample=store_payload(1,&length);
            if(sample)note_sample(sample,length);
        }
    }else if(op==4){
#ifdef STORE_ONLINE_REFRESH
        STORE_ONLINE_REFRESH();
#endif
    }else store_action(i,op);
    desk.dirty=1;
#else
    (void)i;(void)op;
#endif
}
static void store_click(Bounds b,int x,int y){
    if(contains(store_button(b,0,3),x,y)){store_choose(0,3);return;}
#ifdef STORE_ONLINE_REFRESH
    if(contains(store_button(b,0,4),x,y)){store_choose(0,4);return;}
#endif
    for(int i=0;i<3;i++)if(hit(x,y,b.x+20,b.y+APP_TOP+70+STORE_ROW*i,b.w-40,STORE_ROW-4)){
        store_selected=i;
        for(int op=0;op<3;op++)if(contains(store_button(b,i,op),x,y))store_choose(i,op);
        break;
    }
}
static void store_key(int key,int mods){
    if(key==HID_ESC){win_action(APP_STORE,WIN_CLOSE);return;}
    if(mods&(KEY_REPEAT|MOD_SHORTCUT))return;
    if(key==HID_UP)store_selected=(store_selected+2)%3;
    if(key==HID_DOWN||key==HID_TAB)store_selected=(store_selected+1)%3;
    if(key==HID_ENTER||key==HID_KP_ENTER)store_choose(store_selected,0);
    if(key==HID_I)store_choose(store_selected,1);
    if(key==HID_DELETE)store_choose(store_selected,2);
    if(key==HID_R)store_choose(0,3);
#ifdef STORE_ONLINE_REFRESH
    if(key==HID_U)store_choose(0,4);
#endif
}
static int draw_store(Bounds b){
    int x=b.x+24,end=b.x+b.w-24,y=b.y+APP_TOP;
    if(!body_row){
        label(x,y+34,end-225,24,FG,"Apps and driver profiles");
        Bounds r=store_button(b,0,3);
        button(r.x,r.y,r.w,"Import",1);
#ifdef STORE_ONLINE_REFRESH
        r=store_button(b,0,4);
        button(r.x,r.y,r.w,"Download",1);
#endif
        label(x,y+57,end,15,DESK_DIM,"Import a signed catalogue from /usb/native.cat or /workspace/native.cat");
        if(body_pause(1))return 0;
    }
    for(int i=body_row?body_row-1:0;i<3;i++){
        int top=y+70+i*STORE_ROW;
        unsigned have=store_view.installed[i],next=store_view.available[i];
        box(x,top,end-x,STORE_ROW-6,i==store_selected?0x232e43:DESK_BAR);
        if(i==store_selected)box(x,top,3,STORE_ROW-6,DESK_ACCENT);
        label(x+16,top+23,end-315,18,FG,i==2?"Dell ALC255 audio profile":i?"Counter":"Elapsed");
        const char *desc=store_view.profile?store_view.profile:"Limits speaker and headphone previews";
        label(x+16,top+44,end-315,15,DESK_DIM,i==2?desc:i?"C sample for Notepad":"Timer with two independent windows");
        char line[80],*p=line;
        if(have)p=number(append_text(p,"Installed v"),have);
        else p=append_text(p,i?"Not installed":"Built in");
        if(next>have)number(append_text(p,"    /    Available v"),next);
        label(x+16,top+65,end-315,15,BLUE,line);
        const char *actions[]={i==2?"Sound":i?"Edit":"Open",have?"Update":"Install","Remove"};
        for(int op=0;op<3;op++){
            Bounds r=store_button(b,i,op);
            if(store_enabled(i,op))button(r.x,r.y,r.w,actions[op],op==1);
            else label(r.x+10,r.y+19,r.x+r.w,16,0x8693a9,actions[op]);
        }
        if(body_pause(i+2))return 0;
    }
    label(x,y+339,end,16,FG,store_view.status);
    label(x,y+365,end,15,DESK_DIM,"Changes apply when you reopen the app or start the next audio preview.");
#ifdef STORE_ONLINE_REFRESH
    statusbar(b,"Enter   Open   /   I   Install or update   /   Delete   Remove   /   R   Import   /   U   Download");
#else
    statusbar(b,"Enter   Open     /     I   Install or update     /     Delete   Remove     /     R   Import");
#endif
    return 1;
}
