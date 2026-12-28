static int menu_items(void){
    return desk.menu==MENU_START?APPS+1:desk.menu==MENU_DESK?3:desk.menu==MENU_FILE?5:3;
}

static void popup(int menu,int x,int y,int owner){
    desk.menu=menu;desk.item=0;desk.owner=owner;
    desk.menu_x=clamp_value(x,2,desktop_width-225);
    desk.menu_y=clamp_value(y,2,task_y-menu_items()*35-14);
}

static void draw_popup(void){
    if(!desk.menu)return;
    const char *start[APPS+1];
    for(int i=0;i<APPS;i++)start[i]=apps[i].name;
    start[APPS]="Show desktop";
    const char *const home[]={"Display settings","System settings","Show desktop"};
    const char *const folder[]={"Refresh","New folder","Up"};
    const char *const file[]={"Open","New folder","Rename","Delete...","Refresh"};
    const char *const window[]={"Minimize",desk.windows[desk.owner].full?"Restore":"Maximize","Close"};
    const char *const *v=desk.menu==MENU_START?start:desk.menu==MENU_DESK?home:desk.menu==MENU_FILE?file:desk.menu==MENU_FOLDER?folder:window;
    int x=desk.menu_x,y=desk.menu_y;
    begin_layer();box(x-2,y-2,224,menu_items()*35+16,DESK_EDGE);
    box(x,y,220,menu_items()*35+12,DESK_BAR);
    for(int i=0;i<menu_items();i++){
        button(x+8,y+9+35*i,204,v[i],i==desk.item);
        if(desk.menu==MENU_START){
            char key[8];number(append_text(key,"F"),i==APPS?12:i+2);
            label(x+173,y+28+35*i,x+213,15,DESK_DIM,key);
            if(i<APPS)box(x+8,y+16+35*i,3,13,apps[i].color);
        }
    }
}

static void menu_choose(void){
    int i=desk.item,m=desk.menu;
    desk.menu=0;
    if(m==MENU_START){if(i<APPS)show_app(i);else conceal();}
    if(m==MENU_DESK){if(i==2)conceal();else open_settings(i?SEC_SYSTEM:SEC_DISPLAY);}
    if(m==MENU_FOLDER){if(!i)file_list();else if(i==1)file_prompt(FILE_MKDIR);else file_up();}
    if(m==MENU_WINDOW)win_action(desk.owner,i);
    if(m==MENU_FILE){
        if(!i)file_open();
        else if(i==4)file_list();
        else file_prompt(i+1);
    }
}
