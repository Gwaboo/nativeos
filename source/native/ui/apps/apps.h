// Per-window data. The compositor owns title, menu and navigation painting.
// The same registration supplies pointer hit testing and keyboard routing.
typedef struct {
    const MenuBar *menus;
    const NavPane *nav;
    void (*body)(Bounds);
} WindowView;
static const WindowView views[APPS]={
    [APP_FILES]   ={&files_menus,&files_nav,draw_files},
    [APP_CONSOLE] ={&console_menus,NULL,draw_terminal},
    [APP_MONITOR] ={&system_menus,NULL,draw_monitor},
    [APP_SETTINGS]={&system_menus,&settings_nav,draw_settings},
    [APP_NOTEPAD] ={&note_menus,NULL,draw_note}
};
static const MenuBar *app_menus(int id){
    if(id<0||id>=APPS)return NULL;
    if(id==APP_FILES){
        if(computer()||!data_folder()||browser.mode!=FILE_LIST)return &drives_menus;
        if(same_text(browser.path,TRASH_PATH))return &trash_menus;
        if(!under_path(browser.path,HOME_PATH))return &external_menus;
    }
    return views[id].menus;
}
static int app_modal(int id){
    return (id==APP_NOTEPAD&&pad.prompt)||(id==APP_FILES&&browser.mode>=FILE_PATH);
}
static const char *app_title(int id,char *title){
    if(id==APP_NOTEPAD)return note_title(title);
    if(id==APP_FILES&&computer())return "Computer";
    return apps[id].name;
}
// Bounded dispatch keeps the UI freestanding, with no runtime registry.
static void app_key(int id,int key,int mods){
    if(id==APP_NOTEPAD){note_key(key,mods);return;}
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
    if(id==APP_SETTINGS&&desk.section==SEC_DEVICES)return device_scroll(b);
    if(id==APP_FILES)return file_scroll(b);
    if(id==APP_NOTEPAD)return note_scroll(b);
    if(id==APP_CONSOLE)return console_scroll(b);
    return (Scroll){0};
}
static void app_wheel(int id,int wheel,int x){
    if(id==APP_SETTINGS&&((desk.section!=SEC_ABOUT&&desk.section!=SEC_DEVICES)||x<desk.windows[id].b.x+SIDE)){
        select_section(clamp_value(desk.section-wheel,0,SECTIONS-1));
        return;
    }
    if(id==APP_SETTINGS)about.next=0;
    Scroll s=app_scroll(id);
    scroll_to(s,s.top-3*clamp_value(wheel,-32,32));
}
static void app_click(int id,Bounds b,int x,int y,int right){
    int tab=menu_tab_at(id,x,y);
    if(!right&&tab>=0){menu_tab_open(id,tab);return;}
    if(views[id].nav&&!app_modal(id)&&nav_click(views[id].nav,b,x,y))return;
    if(!right&&scroll_press(app_scroll(id),id,x,y)){
        if(id==APP_SETTINGS)about.next=0;
        return;
    }
    if(id==APP_FILES)file_click(b,x,y,right);
    else if(right)popup(MENU_WINDOW,x,y,id);
    else if(id==APP_NOTEPAD)note_click(b,x,y);
    else if(id==APP_SETTINGS)settings_click(b,x,y);
}
static void app_close(int id){
    if(id==APP_SETTINGS){about.next=0;about.offset=0;}
    if(id==APP_FILES){browser.mode=FILE_LIST;browser.offset=0;}
    if(id==APP_CONSOLE)term.input[0]=0;
    if(id==APP_NOTEPAD)note_reset();
}
static void apps_start(void){
    terminal_line("Native " NATIVE_VERSION "   /   Local console");
    terminal_line("Type help for commands.");
}
static void apps_media_changed(void){
    if(shown(APP_SETTINGS)&&desk.section==SEC_DEVICES&&manager.media!=(unsigned)ui_media())device_refresh();
    refresh_desktop();note_check();
    if(browser.media!=(unsigned)ui_media()&&ws_idle()){
        browser.media=ui_media();refresh_devices(0);ui_metrics();desk.dirty=1;
        if(desk.windows[APP_FILES].visible){
            int m=mount_id(browser.path);
            if(m>=2||computer()){
                if(desk.owner==APP_FILES)desk.menu=0;
                file_go("/");
            }
        }
    }
}
static void apps_after_input(void){
    about_tick();
    if(desk.key_test){
        if(foreground()!=APP_SETTINGS||desk.section!=SEC_USB)desk.key_test=0;
        else if(ui_keys(desk.held_keys))desk.dirty=1;
    }
}
