static void desktop_draw(void){
    if(!desk.showing)return;
    begin_frame();
    viewport=desktop_view;
    desktop_base();
    viewport=desktop_view;
    int first=0,top=foreground();
    for(int j=APPS-1;j>=0;j--){
        int id=desk.order[j];
        if(shown(id)&&desk.windows[id].full){first=j;break;}
    }
    for(int j=first;j<APPS;j++){
        int id=desk.order[j];
        if(!shown(id))continue;
        Bounds b=desk.windows[id].b;
        titlebar(id,b,top==id);
        app_draw(id,b);
    }
    draw_popup();viewport=(Damage){0};draw_pointer(&panel);
    panel_valid=present_frame(!panel_valid,raster_span);
    if(!panel_valid)desk.errors++;
    desk.dirty=0;
}

static void desktop_start(void){
    int unit=clamp_value(screen.width/2560,1,4);
    int vw=clamp_value(screen.width,1,1200*unit),vh=clamp_value(screen.height,1,675*unit);
    desktop_view=(Damage){0,0,vw,vh};
    desktop_width=grid_x(screen.width-1)+1;
    desktop_height=grid_y(screen.height-1)+1;
    task_y=desktop_height-BAR_H;
    for(int i=0;i<APPS;i++){
        Bounds b=apps[i].initial;
        b.x=clamp_value(b.x,1,desktop_width-b.w-1);
        b.y=clamp_value(b.y,1,task_y-b.h-1);
        desk.order[i]=i;desk.windows[i].b=b;
    }
    desk.icon=-1;desk.locks=LOCK_NUM;
    desk.last_row=desk.last_win=desk.last_section=desk.next_section=-1;
    desk.wall=surface->base;desk.solid=!desk.wall;
    desk.showing=1;
    apps_start();
    ui_metrics();
}

static void desktop_tick(void){
    if(desk.requested){
        int r=desk.requested;desk.requested=0;
        if(r==5){if(foreground()>=0)conceal();desk.menu=0;}
        else if(r==4)open_settings(SEC_SYSTEM);
        else if(r==6)open_settings(SEC_ABOUT);
        else show_app(r-1);
        desk.dirty=1;
    }
    apps_media_changed();
    unsigned budget=INPUT_QUEUE;
    while(desk.head!=desk.tail&&budget--){
        UiInput e=desk.queue[desk.head];desk.head=(desk.head+1)%INPUT_QUEUE;
        if(e.key)key_event(e.key,e.mods);
        else mouse_event(e);
        desk.dirty=1;desk.events++;
    }
    apps_after_input();
    if(desk.dirty)desktop_draw();
}
