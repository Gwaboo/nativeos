// Bind labels and commands at open time. Keyboard and mouse select the
// same entry even when different folders offer different actions.
enum { POPUP_STEP=35, POPUP_WIDTH=220, ACT_RESTART=200, ACT_SHUTDOWN };
typedef struct {const MenuEntry *rows;int count;void (*choose)(int);} Popup;
#define POPUP(rows,fn) (Popup){rows,sizeof(rows)/sizeof(rows[0]),fn}
#define ITEM(text,cmd) {text,"",cmd}
static const MenuEntry power_items[]={ITEM("Restart...",ACT_RESTART),ITEM("Shut down...",ACT_SHUTDOWN)};
static const MenuEntry desktop_items[]={
    ITEM("Display settings",GO_SETTINGS+SEC_DISPLAY),ITEM("System settings",GO_SETTINGS+SEC_SYSTEM),
    ITEM("Show desktop",GO_DESKTOP)
};
static const MenuEntry window_items[]={
    ITEM("Minimize",WIN_MINIMIZE),ITEM("Maximize",WIN_MAXIMIZE),ITEM("Close",WIN_CLOSE)
};
static void start_choose(int cmd){
    if(cmd==ACT_RESTART)power_prompt(POWER_RESTART);
    else if(cmd==ACT_SHUTDOWN)power_prompt(POWER_OFF);
    else nav_open(cmd);
}
static void window_choose(int cmd){win_action(desk.owner,cmd);}
#include "../apps/files/context.h"

static Popup active_popup;
static Popup popup_model(int menu,int owner){
    switch(menu){
    case MENU_START:return (Popup){NULL,LAUNCHERS+(int)(sizeof power_items/sizeof power_items[0]),start_choose};
    case MENU_DESK:return POPUP(desktop_items,nav_open);
    case MENU_WINDOW:return POPUP(window_items,window_choose);
    case MENU_BAR:{
        const MenuBar *bar=app_menus(owner);
        if(!bar||(unsigned)desk.tab>=(unsigned)bar->count)return (Popup){0};
        const MenuGroup *group=bar->groups+desk.tab;
        return (Popup){group->items,group->count,bar->choose};
    }
    default:return file_popup(menu);
    }
}
#undef ITEM
#undef POPUP
static int menu_items(void){return desk.menu?active_popup.count:0;}
static MenuEntry menu_entry(int i){
    if(desk.menu==MENU_START){
        if(i<LAUNCHERS)return (MenuEntry){launchers[i].label,"",launchers[i].to};
        return power_items[i-LAUNCHERS];
    }
    MenuEntry row=active_popup.rows[i];
    if(desk.menu==MENU_WINDOW&&row.command==WIN_MAXIMIZE&&desk.windows[desk.owner].full)
        row.text="Restore";
    return row;
}
static void popup(int menu,int x,int y,int owner){
    active_popup=popup_model(menu,owner);
    desk.menu=active_popup.count?menu:MENU_NONE;desk.item=0;desk.owner=owner;
    if(menu==MENU_START){
        Bounds area=desktop_area();
        x=area.x+7;
        y=area.y+area.h-menu_items()*POPUP_STEP-14;
    }
    desk.menu_x=clamp_value(x,2,desktop_width-POPUP_WIDTH-5);
    desk.menu_y=clamp_value(y,2,task_y-menu_items()*POPUP_STEP-14);
}
static void menu_choose(void){
    if((unsigned)desk.item>=(unsigned)menu_items()){desk.menu=MENU_NONE;return;}
    int cmd=menu_entry(desk.item).command;
    desk.menu=MENU_NONE;
    active_popup.choose(cmd);
}
static void draw_popup(void){
    if(!desk.menu)return;
    int x=desk.menu_x,y=desk.menu_y,height=menu_items()*POPUP_STEP+12;
    begin_layer();box(x-2,y-2,POPUP_WIDTH+4,height+4,DESK_EDGE);
    box(x,y,POPUP_WIDTH,height,DESK_BAR);
    for(int i=0;i<menu_items();i++){
        MenuEntry entry=menu_entry(i);
        button(x+8,y+9+POPUP_STEP*i,204,entry.text,i==desk.item);
        if(*entry.hint)label(x+113,y+28+POPUP_STEP*i,x+216,15,DESK_DIM,entry.hint);
        if(desk.menu==MENU_START){
            if(i>=LAUNCHERS){
                int yy=y+9+POPUP_STEP*i;
                if(entry.command==ACT_RESTART){
                    box(x+8,yy-5,204,1,DESK_EDGE);
                    nav_icon((Bounds){x+168,yy,34,BUTTON_H},NAV_REFRESH,DESK_DIM);
                }else{
                    int cx=x+185,cy=yy+13;
                    rect(cx-8,cy-7,17,16,7,0xffb7b4);
                    rect(cx-6,cy-5,13,12,6,i==desk.item?DESK_SEL:DESK_BAR);
                    box(cx-3,cy-8,7,6,i==desk.item?DESK_SEL:DESK_BAR);
                    box(cx,cy-9,2,11,0xffb7b4);
                }
                continue;
            }
            if(launchers[i].key){
                char key[8];number(append_text(key,"F"),launchers[i].key-HID_F1+1);
                label(x+173,y+28+POPUP_STEP*i,x+213,15,DESK_DIM,key);
            }
            int id=entry.command==GO_HOME?APP_FILES:entry.command==GO_ELAPSED?APP_ELAPSED:entry.command;
            if(id<APPS)box(x+8,y+16+POPUP_STEP*i,3,13,apps[id].color);
        }
    }
}
