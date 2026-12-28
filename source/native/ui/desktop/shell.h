// Shared focus and input. One live instance per application.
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
    if(id==APP_FILES&&!opened){
        if(!browser.length)file_go("/");
        else file_list();
    }
    if(id==APP_SETTINGS)ui_metrics();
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
    if(!action)w->minimized=1;
    if(action==1){
        if(w->full)w->b=w->restore;
        else{w->restore=w->b;w->b=(Bounds){0,0,desktop_width,task_y-1};}
        w->full=!w->full;
    }
    if(action==2){
        w->visible=0;
        if(id==APP_FILES){browser.mode=FILE_LIST;browser.offset=0;}
        if(id==APP_CONSOLE)term.input[0]=0;
    }
    desk.drag=desk.menu=0;
}
static void settings_button(int n){
    if(!desk.section)show_app(APP_MONITOR);
    else if(desk.section==1){
        if(n==0&&desk.wall)change_wall(0);
        if(n==1)change_wall(1);
        if(n==2)desk.clock_off=!desk.clock_off;
    }else if(desk.section==3)show_app(APP_FILES);
    else if(desk.section==4){
        if(n==3)show_app(APP_MONITOR);
        else if(desk.last_target)ui_frequency(n==2?3100:clamp_value(desk.last_target+(n?100:-100),800,3100));
    }
}
static void menu_choose(void){
    int i=desk.item,m=desk.menu;
    desk.menu=0;
    if(m==MENU_START){if(i<4)show_app(i);else conceal();}
    if(m==MENU_DESK){if(i==2)conceal();else open_settings(i?0:1);}
    if(m==MENU_FOLDER){if(!i)file_list();else if(i==1)file_prompt(FILE_MKDIR);else file_up();}
    if(m==MENU_WINDOW)win_action(desk.owner,i);
    if(m==MENU_FILE){
        if(!i)file_open();
        else if(i==4)file_list();
        else file_prompt(i+1);
    }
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
static void settings_history(int forward){
    if(forward&&desk.next_section>=0){
        desk.last_section=desk.section;desk.section=desk.next_section;desk.next_section=-1;
    }else if(!forward&&desk.last_section>=0){
        desk.next_section=desk.section;desk.section=desk.last_section;desk.last_section=-1;
    }
}
static void key_event(int key,int mods){
    int id=foreground();
    if(key==68){
        desk.key_test=!desk.key_test;desk.held_keys[0]=0;
        if(desk.key_test)open_settings(5);
        return;
    }
    if(key==57||key==71||key==83){
        desk.locks^=key==57?2:key==71?4:1;
        ui_locks(desk.locks);return;
    }
    if(desk.key_test)return;
    if(key>=89&&key<=99&&(!(desk.locks&1)!=!!(mods&34))){
        static const int navigation[]={77,81,78,80,0,79,74,82,75,73,76};
        key=navigation[key-89];mods&=~34;
        if(!key)return;
    }
    if(mods&KEY_REPEAT){
        // Never repeat launcher commands, destructive actions or CPU controls.
        if(desk.menu&&(key!=81&&key!=82))return;
        if(id==APP_SETTINGS&&desk.section==4&&(key==79||key==80||key==16))return;
        if(id==APP_FILES&&browser.mode==FILE_LIST&&key==76)return;
    }
    if(key==0xe3||key==0xe7||key==101||((mods&17)&&key==41)){
        if(desk.menu==MENU_START)desk.menu=0;
        else popup(MENU_START,7,task_y,0);
        return;
    }
    if(mods&0x88){
        if(key==7)conceal();
        if(key==8)show_app(APP_FILES);
        if(key==12)open_settings(0);
        if(key==21)show_app(APP_CONSOLE);
        if(id>=0&&key==82&&!desk.windows[id].full)win_action(id,1);
        if(id>=0&&key==81)win_action(id,desk.windows[id].full?1:0);
        return;
    }
    if(desk.menu){
        if(key==41)desk.menu=0;
        if(key==74)desk.item=0;
        if(key==77)desk.item=menu_items()-1;
        if(key==81||key==82||key==43)
            desk.item=(desk.item+menu_items()+((key==82||(key==43&&(mods&34)))?-1:1))%menu_items();
        if(key==40||key==88)menu_choose();
        return;
    }
    if(key==58){panel.identify=1;return;}
    if(key==41&&panel.identify){panel.identify=0;return;}
    if((mods&68)&&key==43){cycle_windows();return;}
    if((mods&68)&&key==61){if(id>=0)win_action(id,2);return;}
    if((mods&68)&&key==44&&id>=0){
        Bounds b=desk.windows[id].b;popup(MENU_WINDOW,b.x,b.y+TITLE_H,id);return;
    }
    if((mods&17)&&key==26&&id>=0){win_action(id,2);return;}
    if((mods&68)&&!(id==APP_FILES||id==APP_SETTINGS))return;
    if(key>=59&&key<=62){show_app(key-59);return;}
    if(key==63){open_settings(0);return;}
    if(key==69){conceal();return;}
    if(id<0){
        if(key==74)desk.icon=0;
        if(key==77)desk.icon=APPS-1;
        if(key==79||key==80||key==81||key==82||key==43){
            int back=key==80||key==82||(key==43&&(mods&34));
            desk.icon=desk.icon<0?(back?APPS-1:0):(desk.icon+APPS+(back?-1:1))%APPS;
        }
        if((key==40||key==88||key==44)&&desk.icon>=0)show_app(desk.icon);
        if(key==41)desk.icon=-1;
        return;
    }
    if(key==67){win_action(id,1);return;}
    if(key==66){win_action(id,0);return;}
    if(id==APP_FILES){
        if(key==41&&browser.mode==FILE_LIST)win_action(id,2);
        else file_key(key,mods);
    }else if(id==APP_CONSOLE){
        if(key==41&&!term.input[0])win_action(id,2);
        else terminal_key(key,mods);
    }else if(key==41)win_action(id,2);
    else if(id==APP_SETTINGS){
        if(key==74)select_section(0);
        else if(key==77)select_section(5);
        else if(key==81||key==82||key==43||key==75||key==78)
            select_section((desk.section+((key==82||key==75||(key==43&&(mods&34)))?5:1))%6);
        else if((mods&68)&&(key==80||key==79))settings_history(key==79);
        else if(desk.section==1&&(key==4||key==22||key==6))settings_button(key==4?0:key==22?1:2);
        else if(desk.section==4&&(key==80||key==79||key==16))settings_button(key==80?0:key==79?1:2);
        else if(key==40||key==88)settings_button(3);
    }
}
static void file_click(Bounds b,int x,int y,int right){
    int xx=x-b.x,yy=y-b.y;
    if(browser.mode>=FILE_PATH){
        int l=b.x+b.w/2-270,t=b.y+b.h/2-80;
        if(hit(x,y,l+314,t+110,88,27))browser.mode=FILE_LIST;
        if(hit(x,y,l+410,t+110,110,27))file_apply();
        return;
    }
    if(yy<CONTENT_Y){
        if(xx<44)file_history(-1);
        else if(xx<80)file_history(1);
        else if(xx<116)file_up();
        else if(xx<b.w-105)file_prompt(FILE_PATH);
        else file_list();
        return;
    }
    if(xx<SIDE){
        int i=(yy-CONTENT_Y-10)/33;
        if(yy>=CONTENT_Y+10&&i<11&&(i<3||browser_drives[i-3]))file_go(locations[i]);
        return;
    }
    int rows=file_rows();
    if(xx>=b.w-25&&yy>=LIST_Y&&yy<LIST_Y+rows*32){
        desk.drag=DRAG_SCROLL;desk.owner=APP_FILES;
        int count=browser.mode==FILE_VIEW?browser.lines:browser.count;
        browser.offset=count<=rows?0:(yy-LIST_Y)*(count-rows)/(rows*32);
        return;
    }
    if(browser.mode==FILE_VIEW){file_up();return;}
    if(yy<LIST_Y){
        int col=xx-SIDE-15;
        if(col>=0&&col<112)file_prompt(FILE_MKDIR);
        if(col>=117&&col<209)file_prompt(FILE_RENAME);
        if(col>=214&&col<292)file_prompt(FILE_REMOVE);
        if(xx>=b.w-201&&xx<b.w-103)file_page(-1);
        if(xx>=b.w-98)file_page(1);
        return;
    }
    int row=(yy-LIST_Y)/32;
    if(row>=rows||browser.offset+row>=browser.count){if(right)popup(MENU_FOLDER,x,y,APP_FILES);return;}
    browser.sel=browser.offset+row;
    unsigned long long now=ui_ms();
    desk.last_win=-1;
    if(right){popup(MENU_FILE,x,y,APP_FILES);desk.last_row=-1;}
    else if(desk.last_row==browser.sel&&now-desk.last_click<450){
        desk.last_row=-1;file_open();
    }else{desk.last_row=browser.sel;desk.last_click=now;}
}
static void settings_click(Bounds b,int x,int y){
    if(y<CONTENT_Y){
        if(x<44)settings_history(0);
        else if(x<80)settings_history(1);
        else if(x<116)select_section(0);
        else if(x>b.w-105)conceal();
        return;
    }
    if(x<SIDE){if(y>=CONTENT_Y+10)select_section((y-CONTENT_Y-10)/39);return;}
    x-=SIDE+26;y-=CONTENT_Y+105;
    if(!desk.section&&hit(x,y,0,230,146,27))settings_button(0);
    if(desk.section==1&&y>=115&&y<142&&x>=0&&x<436)settings_button(x<135?0:x<270?1:2);
    if(desk.section==3&&hit(x,y,0,180,128,27))settings_button(0);
    if(desk.section==4&&y>=150&&y<177&&x>=0&&x<475)settings_button(x<125?0:x<250?1:x<355?2:3);
}
static void drag_event(int x,int y){
    Bounds *b=&desk.windows[desk.owner].b;
    if(desk.drag==DRAG_MOVE){
        b->x=clamp_value(x-desk.grab_x,0,desktop_width-b->w);
        b->y=clamp_value(y-desk.grab_y,0,task_y-b->h-1);
    }else if(desk.drag==DRAG_SIZE){
        b->w=clamp_value(x-b->x+desk.grab_x,WIN_MIN_W,desktop_width-b->x);
        b->h=clamp_value(y-b->y+desk.grab_y,WIN_MIN_H,task_y-b->y-1);
        if(desk.owner==APP_FILES&&browser.mode<=FILE_VIEW)file_step(0);
    }else if(desk.drag==DRAG_SCROLL){
        int rows=file_rows(),h=rows*32;
        int count=browser.mode==FILE_VIEW?browser.lines:browser.count;
        browser.offset=count<=rows?0:clamp_value(y-b->y-LIST_Y,0,h-1)*(count-rows+1)/h;
    }
}
static void mouse_event(UiInput e){
    int x=e.x,y=e.y,edge=e.buttons&~desk.buttons;
    desk.buttons=e.buttons;
    if(!(e.buttons&1))desk.drag=0;
    if(desk.drag){drag_event(x,y);return;}
    if(desk.menu){
        int in=hit(x,y,desk.menu_x,desk.menu_y+6,220,menu_items()*35);
        if(in)desk.item=(y-desk.menu_y-6)/35;
        if(edge){if(in&&(edge&1))menu_choose();else desk.menu=0;}
        return;
    }
    if(e.wheel){
        int id=foreground();
        if(id==APP_FILES&&browser.mode<=FILE_VIEW)file_step(e.wheel>0?-1:1);
        if(id==APP_CONSOLE)terminal_key(e.wheel>0?75:78,0);
        if(id==APP_SETTINGS)select_section(clamp_value(desk.section+(e.wheel>0?-1:1),0,5));
        return;
    }
    if(!(edge&3))return;
    int right=edge&2;
    if(y>=task_y){
        if(x>=desktop_width-460)x-=desktop_width-1600;
        else if(x>=293){if(right)popup(MENU_DESK,x,y,0);return;}
        if(x<113)popup(MENU_START,7,task_y,0);
        else if(x<293){
            int id=clamp_value((x-116)/44,0,3);
            if(right&&shown(id))popup(MENU_WINDOW,x,y,id);
            else if(id==foreground())win_action(id,0);
            else show_app(id);
        }else if(x>=1140&&x<1446)open_settings(2);
        else if(x>=1446&&x<1526)open_settings(4);
        else if(x>=1582)conceal();
        else if(right)popup(MENU_DESK,x+desktop_width-1600,y,0);
        return;
    }
    for(int i=APPS-1;i>=0;i--){
        int id=desk.order[i];
        Window *w=desk.windows+id;Bounds b=w->b;
        if(!shown(id)||!hit(x,y,b.x,b.y,b.w,b.h))continue;
        focus_app(id);desk.owner=id;
        int xx=x-b.x,yy=y-b.y;
        if(yy<TITLE_H){
            if(right){popup(MENU_WINDOW,x,y,id);return;}
            if(xx>=b.w-132){win_action(id,(xx-b.w+132)/44);return;}
            unsigned long long now=ui_ms();
            if(desk.last_win==id&&now-desk.last_click<360){desk.last_win=-1;win_action(id,1);return;}
            desk.last_win=id;desk.last_click=now;desk.last_row=-1;
            if(!w->full){desk.drag=DRAG_MOVE;desk.grab_x=xx;desk.grab_y=yy;}
        }else if(!w->full&&xx>=b.w-21&&yy>=b.h-21){
            desk.drag=DRAG_SIZE;desk.grab_x=b.w-xx;desk.grab_y=b.h-yy;
        }else if(id==APP_FILES)file_click(b,x,y,right);
        else if(right)popup(MENU_WINDOW,x,y,id);
        else if(id==APP_SETTINGS)settings_click(b,xx,yy);
        return;
    }
    if(right)popup(MENU_DESK,x,y,0);
    else if(x<124&&y>=9&&y<447)show_app((y-9)*3/328);
}
static void desktop_start(void){
    int unit=clamp_value(screen.width/2560,1,4);
    int vw=clamp_value(screen.width,1,1200*unit),vh=clamp_value(screen.height,1,675*unit);
    desktop_view=(Damage){0,0,vw,vh};
    desktop_width=grid_x(screen.width-1)+1;
    desktop_height=grid_y(screen.height-1)+1;
    task_y=desktop_height-BAR_H;
    const Bounds defaults[]={{176,100,744,504},{352,264,856,512},{838,386,772,496},{150,75,884,526}};
    for(int i=0;i<APPS;i++){
        Bounds b=defaults[i];
        b.x=clamp_value(b.x,1,desktop_width-b.w-1);
        b.y=clamp_value(b.y,1,task_y-b.h-1);
        desk.order[i]=i;desk.windows[i].b=b;
    }
    desk.icon=-1;desk.locks=1;
    desk.last_row=desk.last_win=desk.last_section=desk.next_section=-1;
    desk.wall=surface->base;desk.solid=!desk.wall;
    desk.showing=1;
    terminal_line("Native " NATIVE_VERSION "   /   Local console");
    terminal_line("Type help for commands.");
    ui_metrics();
}
static void desktop_tick(void){
    if(desk.requested){
        int r=desk.requested;desk.requested=0;
        if(r==5){if(foreground()>=0)conceal();desk.menu=0;}
        else if(r==4)open_settings(0);
        else show_app(r-1);
        desk.dirty=1;
    }
    if(shown(APP_FILES)&&browser.media!=(unsigned)ui_media()){
        browser.mode=FILE_LIST;file_go("/");ui_metrics();desk.dirty=1;
    }
    unsigned budget=48;
    while(desk.head!=desk.tail&&budget--){
        UiInput e=desk.queue[desk.head];desk.head=(desk.head+1)%48;
        if(e.key)key_event(e.key,e.mods);
        else mouse_event(e);
        desk.dirty=1;desk.events++;
    }
    if(desk.key_test){
        if(foreground()!=APP_SETTINGS||desk.section!=5)desk.key_test=0;
        else if(ui_keys(desk.held_keys))desk.dirty=1;
    }
    if(desk.dirty)desktop_draw();
}
