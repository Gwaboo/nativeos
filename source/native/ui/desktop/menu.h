static int menu_items(void){
    switch(desk.menu){
    case MENU_BAR:return current_group()->count;
    case MENU_START:return LAUNCHERS+2;
    case MENU_EMPTY:return 1;
    case MENU_DRIVE:return 2;
    case MENU_FILE:return under_path(browser.path,HOME_PATH)?6:5;
    default:return 3;
    }
}

static void popup(int menu,int x,int y,int owner){
    desk.menu=menu;desk.item=0;desk.owner=owner;
    desk.menu_x=clamp_value(x,2,desktop_width-225);
    desk.menu_y=clamp_value(y,2,task_y-menu_items()*35-14);
}

static void draw_popup(void){
    if(!desk.menu)return;
    const char *start[LAUNCHERS+2];
    for(int i=0;i<LAUNCHERS;i++)start[i]=launchers[i].label;
    start[LAUNCHERS]="Restart...";start[LAUNCHERS+1]="Shut down...";
    const char *const empty[]={"Refresh"};
    const char *const drive[]={"Open","Refresh"};
    const char *const home[]={"Display settings","System settings","Show desktop"};
    const char *const folder[]={"Refresh","New folder","Up"};
    const char *const file[]={"Open","New folder","Rename","Delete...","Refresh",same_text(browser.path,TRASH_PATH)?"Move to Home":"Desktop shortcut"};
    const char *const window[]={"Minimize",desk.windows[desk.owner].full?"Restore":"Maximize","Close"};
    const char *const *v=window;
    const MenuEntry *commands=NULL;
    switch(desk.menu){
    case MENU_BAR:commands=current_group()->items;break;
    case MENU_EMPTY:v=empty;break;
    case MENU_DRIVE:v=drive;break;
    case MENU_START:v=start;break;
    case MENU_DESK:v=home;break;
    case MENU_FILE:v=file;break;
    case MENU_FOLDER:v=folder;break;
    }
    int x=desk.menu_x,y=desk.menu_y;
    begin_layer();box(x-2,y-2,224,menu_items()*35+16,DESK_EDGE);
    box(x,y,220,menu_items()*35+12,DESK_BAR);
    for(int i=0;i<menu_items();i++){
        button(x+8,y+9+35*i,204,commands?commands[i].text:v[i],i==desk.item);
        if(commands&&*commands[i].hint)label(x+113,y+28+35*i,x+216,15,DESK_DIM,commands[i].hint);
        if(desk.menu==MENU_START){
            if(i>=LAUNCHERS){
                int yy=y+9+35*i;
                if(i==LAUNCHERS){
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
            char key[8];number(append_text(key,"F"),launchers[i].key-HID_F1+1);
            label(x+173,y+28+35*i,x+213,15,DESK_DIM,key);
            if(i<APPS)box(x+8,y+16+35*i,3,13,apps[i].color);
        }
    }
}

static void menu_choose(void){
    int i=desk.item,m=desk.menu;
    desk.menu=0;
    if(m==MENU_BAR){
        const MenuBar *bar=app_menus(desk.owner);
        if(bar&&desk.tab<bar->count&&i<bar->groups[desk.tab].count)
            bar->choose(bar->groups[desk.tab].items[i].command);
        return;
    }
    if(m==MENU_START){
        if(i<LAUNCHERS)nav_open(launchers[i].to);
        else power_prompt(i==LAUNCHERS?POWER_RESTART:POWER_OFF);
    }
    if(m==MENU_EMPTY)file_list();
    if(m==MENU_DRIVE){if(i)file_list();else file_open();}
    if(m==MENU_DESK){if(i==2)conceal();else nav_open(GO_SETTINGS+(i?SEC_SYSTEM:SEC_DISPLAY));}
    if(m==MENU_FOLDER){if(!i)file_list();else if(i==1)file_prompt(FILE_MKDIR);else file_up();}
    if(m==MENU_WINDOW)win_action(desk.owner,i);
    if(m==MENU_FILE){
        if(!i)file_open();
        else if(i==4)file_list();
        else if(i==5){if(same_text(browser.path,TRASH_PATH))move_home();else file_shortcut();}
        else file_prompt(i+1);
    }
}
