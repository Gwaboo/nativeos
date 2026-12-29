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
        window_draw(id,b,top==id);
    }
    draw_popup();power_draw();viewport=(Damage){0};draw_pointer(&panel);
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

static void dispatch_input(void){
    UiInput e=desk.queue[desk.head];desk.head=(desk.head+1)%INPUT_QUEUE;
    if(e.key)key_event(e.key,e.mods);
    else mouse_event(e);
    if(desk.lost_pointer&&desk.head==desk.tail){
        desk.buttons=panel.buttons;desk.drag=DRAG_NONE;desk.lost_pointer=0;
    }
    desk.dirty=1;desk.events++;
}
// No volume refresh, command execution or hardware programming here.
// One frame per batch. Never bypass an event that needs the normal stack.
static inline int desktop_progress(void){
    if(desk.head==desk.tail&&!paint_charts&&!about.next)return 0;
    if(!desk.showing||desk.requested||(desk.dispatching&&power_dialog.request))return 0;
    enum { INPUT_BATCH=8 };
    unsigned budget=INPUT_BATCH;
    int repaint=desk.dispatching&&desk.dirty;
    desk.borrowed=1;
    while(desk.head!=desk.tail&&budget&&local_input(desk.queue[desk.head])){
        dispatch_input();
        budget--;
    }
    if(!desk.dispatching)apps_after_input();
    // Retain the caller's invalidation across a partially filled list.
    if(paint_charts||(desk.dirty&&(!repaint||budget!=INPUT_BATCH))){
        paint_charts=0;desktop_draw();
    }
    if(repaint)desk.dirty=1;
    desk.borrowed=0;
    return !budget&&desk.head!=desk.tail&&local_input(desk.queue[desk.head]);
}
static void desktop_tick(void){
    desk.dispatching=1;
    if(desk.requested){
        int r=desk.requested;desk.requested=0;
        if(!power_dialog.request)nav_request(r);
        desk.dirty=1;
    }
    apps_media_changed();
    unsigned budget=INPUT_QUEUE;
    while(desk.head!=desk.tail&&budget--)dispatch_input();
    apps_after_input();
    if(sound.listening&&(foreground()!=APP_SETTINGS||desk.section!=SEC_SOUND))
        sound_action(SOUND_CLOSE,1,0);
    if(desk.dirty)desktop_draw();
    desk.dispatching=0;
}
