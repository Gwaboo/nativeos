enum { OPEN_MONITOR, WALL_ALPINE, WALL_SOLID, TOGGLE_CLOCK, SCREEN_SAVER, OPEN_FILES,
       OPEN_DEVICES, CPU_MONITOR, CPU_DOWN, CPU_UP, CPU_MAX };
typedef struct {unsigned char section;Button bounds;const char *label;} SettingAction;
static const SettingAction settings_actions[]={
    [OPEN_MONITOR]={SEC_SYSTEM, {0,230,146},"Open Monitor"},
    [OPEN_DEVICES]={SEC_SYSTEM, {156,230,175},"Device Manager"},
    [WALL_ALPINE] ={SEC_DISPLAY,{0,0,80},"Alpine"},
    [WALL_SOLID]  ={SEC_DISPLAY,{89,0,73},"Solid"},
    [TOGGLE_CLOCK]={SEC_DISPLAY,{171,0,114},"Hide clock"},
    [SCREEN_SAVER]={SEC_DISPLAY,{294,0,218},"Screen saver (B)   "},
    [OPEN_FILES]  ={SEC_STORAGE,{0,180,128},"Computer"},
    [CPU_MONITOR] ={SEC_CPU,{UI_FREQ_CONTROL?355:0,UI_FREQ_CONTROL?150:110,120},"Monitor"},
#ifndef NATIVE_PORTABLE
    [CPU_DOWN]    ={SEC_CPU,{0,150,116},"-" PROFILE_TEXT(PLATFORM_FREQ_STEP) " MHz"},
    [CPU_UP]      ={SEC_CPU,{125,150,116},"+" PROFILE_TEXT(PLATFORM_FREQ_STEP) " MHz"},
    [CPU_MAX]     ={SEC_CPU,{250,150,96},"Max"},
#endif
};
enum { SETTING_ACTIONS=sizeof settings_actions/sizeof settings_actions[0] };
static Bounds settings_body(Bounds b){
    return (Bounds){b.x+SIDE+26,b.y+CONTENT_Y+88,b.w-SIDE-44,b.h-CONTENT_Y-118};
}
#include "sound.h"
#include "wireless.h"
static void settings_changed(void){
    sound_action(desk.section==SEC_SOUND?SOUND_OPEN:SOUND_CLOSE,0,0);
    device_sync();
}
static void select_section(int n){
    if(desk.section==SEC_DISPLAY&&timing.remaining)return;
    if(n>=0&&n<SECTIONS&&n!=desk.section){
        about.next=0;
        if(n==SEC_ABOUT)about.offset=0;
        desk.last_section=desk.section;desk.section=n;desk.next_section=-1;
        settings_changed();
    }
}
static void change_wall(int solid){
    desk.solid=solid||!desk.wall;
    canvas_background(desk.solid?NULL:desk.wall);
}
static void settings_history(int forward){
    if(desk.section==SEC_DISPLAY&&timing.remaining)return;
    about.next=0;
    if(forward&&desk.next_section>=0){
        desk.last_section=desk.section;desk.section=desk.next_section;desk.next_section=-1;
    }else if(!forward&&desk.last_section>=0){
        desk.next_section=desk.section;desk.section=desk.last_section;desk.last_section=-1;
    }
    settings_changed();
}

static void settings_action(int action){
    switch(action){
    case OPEN_DEVICES:nav_open(GO_SETTINGS+SEC_DEVICES);break;
    case OPEN_MONITOR:case CPU_MONITOR:nav_open(APP_MONITOR);break;
    case WALL_ALPINE:if(desk.wall)change_wall(0);break;
    case WALL_SOLID:change_wall(1);break;
    case TOGGLE_CLOCK:desk.clock_off=!desk.clock_off;break;
    case SCREEN_SAVER:{
        unsigned next=blank_index(desk.blank_minutes)+1;
        desk.blank_minutes=next<sizeof blank_options?blank_options[next]:0;
        break;
    }
    case OPEN_FILES:nav_open(GO_COMPUTER);break;
    case CPU_DOWN:case CPU_UP:case CPU_MAX:
        if(UI_FREQ_CONTROL&&desk.last_target){
            int step=action==CPU_UP?PLATFORM_FREQ_STEP:-PLATFORM_FREQ_STEP;
            int target=clamp_value(desk.last_target+step,PLATFORM_FREQ_MIN,PLATFORM_FREQ_MAX);
            ui_frequency(action==CPU_MAX?PLATFORM_FREQ_MAX:target);
        }
        break;
    }
#ifdef NATIVE_OUTPUT
    if(action==WALL_SOLID||action==TOGGLE_CLOCK||action==SCREEN_SAVER||
       (action==WALL_ALPINE&&desk.wall))save_desktop();
#endif
}
static Scroll settings_scroll(Bounds b){
    if(desk.section==SEC_WIFI)return wireless_scroll(settings_body(b));
    if(desk.section==SEC_ABOUT)return about_scroll(b);
    if(desk.section==SEC_DEVICES)return device_scroll(b);
    return (Scroll){0};
}
static int settings_wheel(Bounds b,int wheel,int x){
    if(x>=b.x+SIDE&&(desk.section==SEC_ABOUT||desk.section==SEC_DEVICES||desk.section==SEC_WIFI))return 0;
    select_section(clamp_value(desk.section-wheel,0,SECTIONS-1));
    return 1;
}
static int settings_close(void){
    if(desk.section==SEC_DISPLAY&&timing.remaining){
        mode_confirm(0);
        if(timing.remaining)return 0;
    }
    sound_action(SOUND_CLOSE,0,0);about.next=0;about.offset=0;return 1;
}
static void settings_key(int key,int mods){
    if(desk.section==SEC_DISPLAY&&timing.remaining){
        if(!(mods&KEY_REPEAT)&&(key==HID_ESC||key==HID_K))mode_confirm(key==HID_K);
        return;
    }
    if(desk.drag==DRAG_MONITOR){
        if(key==HID_ESC)desk.drag=DRAG_NONE;
        return;
    }
    if(desk.section==SEC_DISPLAY&&(mods&MOD_SHIFT)&&(key==HID_UP||key==HID_DOWN)){
        display_key(key,mods);return;
    }
    if((mods&KEY_REPEAT)&&desk.section==SEC_CPU&&(key==HID_RIGHT||key==HID_LEFT||key==HID_M))return;
    if(key==HID_ESC){win_action(APP_SETTINGS,WIN_CLOSE);return;}
    if(desk.section==SEC_DEVICES&&!(mods&(MOD_ALT|MOD_CTRL))){
        if(key==HID_S&&!(mods&(KEY_REPEAT|MOD_SHORTCUT))){store_focus(device_package());return;}
        if((mods&KEY_REPEAT)&&(key==HID_SPACE||key==HID_ENTER||key==HID_KP_ENTER))return;
        if(tree_key(&manager.tree,device_area(desk.windows[APP_SETTINGS].b),key))return;
    }
    if(desk.section==SEC_ABOUT&&!(mods&(MOD_ALT|MOD_CTRL))){
        Bounds b=desk.windows[APP_SETTINGS].b;
        if(key==HID_SPACE){
            if(!(mods&KEY_REPEAT))about_toggle(b);
            return;
        }
        if(scroll_key(about_scroll(b),key)){about.next=0;return;}
    }
    if(desk.section==SEC_WIFI&&!(mods&(MOD_ALT|MOD_CTRL))&&wireless_key(key,mods))return;
    if(key==HID_HOME)select_section(SEC_SYSTEM);
    else if(key==HID_END)select_section(SECTIONS-1);
    else if(key==HID_DOWN||key==HID_UP||key==HID_TAB||key==HID_PAGE_UP||key==HID_PAGE_DOWN){
        int back=key==HID_UP||key==HID_PAGE_UP||(key==HID_TAB&&(mods&MOD_SHIFT));
        select_section((desk.section+(back?SECTIONS-1:1))%SECTIONS);
    }else if((mods&MOD_ALT)&&(key==HID_LEFT||key==HID_RIGHT))settings_history(key==HID_RIGHT);
    else if(desk.section==SEC_DISPLAY){
        display_key(key,mods);
        if(key==HID_A)settings_action(WALL_ALPINE);
        if(key==HID_S)settings_action(WALL_SOLID);
        if(key==HID_C)settings_action(TOGGLE_CLOCK);
        if(key==HID_B&&!(mods&(KEY_REPEAT|MOD_SHORTCUT)))settings_action(SCREEN_SAVER);
    }else if(desk.section==SEC_SOUND)sound_key(key,mods);
    else if(key==HID_ENTER||key==HID_KP_ENTER){
        if(desk.section==SEC_SYSTEM||desk.section==SEC_CPU)settings_action(OPEN_MONITOR);
        if(desk.section==SEC_STORAGE)settings_action(OPEN_FILES);
    }else if(UI_FREQ_CONTROL&&desk.section==SEC_CPU){
        if(key==HID_LEFT)settings_action(CPU_DOWN);
        if(key==HID_RIGHT)settings_action(CPU_UP);
        if(key==HID_M)settings_action(CPU_MAX);
    }
}
static void settings_location(char *s){
    append_text(append_text(s,"Settings  /  "),sections[desk.section]);
}
static int settings_row(int i,char *title,int *selected){
    if(i>=SECTIONS)return 0;
    append_text(title,sections[i]);*selected=desk.section==i;return 1;
}
static void settings_button(int action){
    switch(action){
    case NAV_BACK:settings_history(0);break;
    case NAV_NEXT:settings_history(1);break;
    case NAV_UP:select_section(SEC_SYSTEM);break;
    case NAV_ACTION:nav_open(GO_DESKTOP);break;
    }
}
static int settings_enabled(int action){
    if(desk.section==SEC_DISPLAY&&timing.remaining)return 0;
    if(action==NAV_BACK)return desk.last_section>=0;
    if(action==NAV_NEXT)return desk.next_section>=0;
    if(action==NAV_UP)return desk.section!=SEC_SYSTEM;
    return action==NAV_ACTION;
}
static const NavPane settings_nav={"Desktop",NAV_DESKTOP,SECTIONS,settings_location,settings_row,select_section,settings_button,settings_enabled};
static void settings_click(Bounds b,int x,int y){
    if(desk.section==SEC_DEVICES){
        if(contains(device_package_button(b),x,y))store_focus(device_package());
        else tree_click(&manager.tree,device_area(b),x,y);
        return;
    }
    if(desk.section==SEC_ABOUT){
        if(contains(button_rect(b,about_play),x,y))about_toggle(b);
        else about.next=0;
        return;
    }
    Bounds body=settings_body(b);
    if(desk.section==SEC_DISPLAY){
        if(display_click(body,x,y))return;
        body=display_wall(body);
    }
    if(desk.section==SEC_WIFI){wireless_click(body,x,y);return;}
    if(desk.section==SEC_SOUND){sound_click(body,x,y);return;}
    for(int i=0;i<SETTING_ACTIONS;i++){
        const SettingAction *a=settings_actions+i;
        if(a->section==desk.section&&contains(button_rect(body,a->bounds),x,y)){
            settings_action(i);return;
        }
    }
}
