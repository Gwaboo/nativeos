static void focus_app(int id){
    int at=0;while(at<APPS&&desk.order[at]!=id)at++;
    if(at==APPS)return;
    for(;at<APPS-1;at++)desk.order[at]=desk.order[at+1];
    desk.order[APPS-1]=id;
    desk.menu=desk.drag=0;
}

static void show_app(int id){
    if(id<0||id>=APPS)return;
    Window *w=desk.windows+id;
    int opened=w->visible;
    w->visible=1;w->minimized=0;
    focus_app(id);
    app_open(id,opened);
}

static void conceal(void){
    if(foreground()>=0){
        desk.full_mask=0;
        for(int i=0;i<APPS;i++)if(shown(i)){
            desk.full_mask|=1<<i;desk.windows[i].minimized=1;
        }
    }else{
        for(int i=0;i<APPS;i++)if(desk.full_mask&(1<<i))desk.windows[i].minimized=0;
        desk.full_mask=0;
    }
    desk.drag=desk.menu=0;desk.icon=-1;
}

static void win_action(int id,int action){
    Window *w=desk.windows+id;
    if(action==WIN_MINIMIZE)w->minimized=1;
    if(action==WIN_MAXIMIZE){
        if(w->full)w->b=w->restore;
        else{w->restore=w->b;w->b=(Bounds){0,0,desktop_width,task_y-1};}
        w->full=!w->full;
    }
    if(action==WIN_CLOSE){
        w->visible=0;
        app_close(id);
    }
    desk.drag=desk.menu=0;
}

static void cycle_windows(void){
    int top=foreground(),candidate=-1;
    for(int j=APPS-1;j>=0;j--){
        int id=desk.order[j];
        if(id!=top&&desk.windows[id].visible){candidate=id;break;}
    }
    if(candidate<0)return;
    if(top>=0){
        int i=APPS-1;while(i&&desk.order[i]!=top)i--;
        while(i){desk.order[i]=desk.order[i-1];i--;}
        desk.order[0]=top;
    }
    show_app(candidate);
}
