// The catalogue and installed generations may change through SSH. Capture
// a coherent view once per frame. Only input actions perform store I/O.
static struct {
    unsigned installed[2],available[2];
    char status[97];
} store_view;
static int store_selected;
static void store_snapshot(void){
#ifdef NATIVE_ELAPSED_HOST_H
    if(!shown(APP_STORE))return;
    for(unsigned i=0;i<2;i++){
        store_view.installed[i]=store_installed(i);
        store_view.available[i]=store_available(i);
    }
    copy_text(store_view.status,sizeof store_view.status,store_status?store_status:"");
#endif
}
enum { STORE_ROW=102 };
static Bounds store_button(Bounds b,int i,int op){
    if(op==3)return (Bounds){b.x+b.w-121,b.y+APP_TOP+24,97,BUTTON_H};
    return (Bounds){b.x+b.w-327+op*101,b.y+APP_TOP+113+STORE_ROW*i,92,BUTTON_H};
}
static int store_enabled(int i,int op){
    unsigned have=store_view.installed[i],next=store_view.available[i];
    if(op==0)return !i||have;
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
        else{
            unsigned length=0;
            const unsigned char *sample=store_payload(1,&length);
            if(sample)note_sample(sample,length);
        }
    }else store_action(i,op);
    desk.dirty=1;
#else
    (void)i;(void)op;
#endif
}
static void store_click(Bounds b,int x,int y){
    if(contains(store_button(b,0,3),x,y)){store_choose(0,3);return;}
    for(int i=0;i<2;i++)if(hit(x,y,b.x+20,b.y+APP_TOP+80+STORE_ROW*i,b.w-40,STORE_ROW-4)){
        store_selected=i;
        for(int op=0;op<3;op++)if(contains(store_button(b,i,op),x,y))store_choose(i,op);
        break;
    }
}
static void store_key(int key,int mods){
    if(key==HID_ESC){win_action(APP_STORE,WIN_CLOSE);return;}
    if(mods&(KEY_REPEAT|MOD_SHORTCUT))return;
    if(key==HID_UP||key==HID_DOWN||key==HID_TAB)store_selected^=1;
    if(key==HID_ENTER||key==HID_KP_ENTER)store_choose(store_selected,0);
    if(key==HID_I)store_choose(store_selected,1);
    if(key==HID_DELETE)store_choose(store_selected,2);
    if(key==HID_R)store_choose(0,3);
}
static int draw_store(Bounds b){
    int x=b.x+24,end=b.x+b.w-24,y=b.y+APP_TOP;
    if(!body_row){
        label(x,y+42,end-112,24,FG,"Apps and updates");
        Bounds r=store_button(b,0,3);
        button(r.x,r.y,r.w,"Import",1);
        label(x,y+66,end,15,DESK_DIM,"Import a signed catalogue from /usb/native.cat or /workspace/native.cat");
        if(body_pause(1))return 0;
    }
    for(int i=body_row?body_row-1:0;i<2;i++){
        int top=y+80+i*STORE_ROW;
        unsigned have=store_view.installed[i],next=store_view.available[i];
        box(x,top,end-x,STORE_ROW-6,i==store_selected?0x232e43:DESK_BAR);
        if(i==store_selected)box(x,top,3,STORE_ROW-6,DESK_ACCENT);
        label(x+16,top+29,end-315,20,FG,i?"Counter":"Elapsed");
        label(x+16,top+53,end-315,16,DESK_DIM,i?"C sample for Notepad":"Timer with two independent windows");
        char line[80],*p=line;
        if(have)p=number(append_text(p,"Installed v"),have);
        else p=append_text(p,i?"Not installed":"Built in");
        if(next>have)number(append_text(p,"    /    Available v"),next);
        label(x+16,top+78,end-315,15,BLUE,line);
        const char *actions[]={i?"Edit":"Open",have?"Update":"Install","Remove"};
        for(int op=0;op<3;op++){
            Bounds r=store_button(b,i,op);
            if(store_enabled(i,op))button(r.x,r.y,r.w,actions[op],op==1);
            else label(r.x+10,r.y+19,r.x+r.w,16,0x8693a9,actions[op]);
        }
        if(body_pause(i+2))return 0;
    }
    label(x,y+311,end,16,FG,store_view.status);
    label(x,y+343,end,15,DESK_DIM,"Running timers keep their version until closed. Removing Elapsed restores the built-in app.");
    statusbar(b,"Enter   Open     /     I   Install or update     /     Delete   Remove     /     R   Import");
    return 1;
}
