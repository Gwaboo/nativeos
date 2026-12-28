// Bounded dispatch keeps the UI freestanding, with no runtime registry.
static void app_draw(int id,Bounds b){
    if(id==APP_FILES)draw_files(b);
    if(id==APP_CONSOLE)draw_terminal(b);
    if(id==APP_MONITOR)draw_monitor(b);
    if(id==APP_SETTINGS)draw_settings(b);
}
static void app_key(int id,int key,int mods){
    if(id==APP_FILES){
        if(key==HID_ESC&&browser.mode==FILE_LIST)win_action(id,WIN_CLOSE);
        else file_key(key,mods);
    }else if(id==APP_CONSOLE){
        if(key==HID_ESC&&!term.input[0])win_action(id,WIN_CLOSE);
        else terminal_key(key,mods);
    }else if(key==HID_ESC)win_action(id,WIN_CLOSE);
    else if(id==APP_SETTINGS)settings_key(key,mods);
}
static Scroll app_scroll(int id){
    if(id<0||id>=APPS)return (Scroll){0};
    Bounds b=desk.windows[id].b;
    if(id==APP_SETTINGS&&desk.section==SEC_ABOUT)return about_scroll(b);
    if(id==APP_FILES)return file_scroll(b);
    if(id==APP_CONSOLE)return console_scroll(b);
    return (Scroll){0};
}
static void app_wheel(int id,int wheel,int x){
    if(id==APP_SETTINGS&&(desk.section!=SEC_ABOUT||x<desk.windows[id].b.x+SIDE)){
        select_section(clamp_value(desk.section-wheel,0,SECTIONS-1));
        return;
    }
    if(id==APP_SETTINGS)about.next=0;
    Scroll s=app_scroll(id);
    scroll_to(s,s.top-3*clamp_value(wheel,-32,32));
}
static void app_click(int id,Bounds b,int x,int y,int right){
    if(!right&&scroll_press(app_scroll(id),id,x,y)){
        if(id==APP_SETTINGS)about.next=0;
        return;
    }
    if(id==APP_FILES)file_click(b,x,y,right);
    else if(right)popup(MENU_WINDOW,x,y,id);
    else if(id==APP_SETTINGS)settings_click(b,x,y);
}
static void app_open(int id,int opened){
    if(id==APP_FILES&&!opened){
        if(!browser.length)file_go("/");
        else file_list();
    }
    if(id==APP_SETTINGS)ui_metrics();
}
static void app_close(int id){
    if(id==APP_SETTINGS){about.next=0;about.offset=0;}
    if(id==APP_FILES){browser.mode=FILE_LIST;browser.offset=0;}
    if(id==APP_CONSOLE)term.input[0]=0;
}
static void apps_start(void){
    terminal_line("Native " NATIVE_VERSION "   /   Local console");
    terminal_line("Type help for commands.");
}
static void apps_media_changed(void){
    if(shown(APP_FILES)&&browser.media!=(unsigned)ui_media()){
        browser.mode=FILE_LIST;file_go("/");ui_metrics();desk.dirty=1;
    }
}
static void apps_after_input(void){
    about_tick();
    if(desk.key_test){
        if(foreground()!=APP_SETTINGS||desk.section!=SEC_USB)desk.key_test=0;
        else if(ui_keys(desk.held_keys))desk.dirty=1;
    }
}
