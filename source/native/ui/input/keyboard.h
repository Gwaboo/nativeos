static void key_event(int key,int mods){
    int id=foreground();
    if(key==HID_F11){
        desk.key_test=!desk.key_test;desk.held_keys[0]=0;
        if(desk.key_test)open_settings(SEC_USB);
        return;
    }
    if(key==HID_CAPS_LOCK||key==HID_SCROLL_LOCK||key==HID_NUM_LOCK){
        desk.locks^=key==HID_CAPS_LOCK?LOCK_CAPS:key==HID_SCROLL_LOCK?LOCK_SCROLL:LOCK_NUM;
        ui_locks(desk.locks);return;
    }
    if(desk.key_test)return;
    if(key>=HID_KP_1&&key<=HID_KP_DOT&&(!(desk.locks&LOCK_NUM)!=!!(mods&MOD_SHIFT))){
        static const unsigned char navigation[]={
            HID_END,HID_DOWN,HID_PAGE_DOWN,HID_LEFT,0,HID_RIGHT,HID_HOME,HID_UP,
            HID_PAGE_UP,HID_INSERT,HID_DELETE
        };
        key=navigation[key-HID_KP_1];mods&=~MOD_SHIFT;
        if(!key)return;
    }
    if(mods&KEY_REPEAT){
        // Never repeat launcher commands, destructive actions or CPU controls.
        if(desk.menu&&(key!=HID_DOWN&&key!=HID_UP))return;
        if(id==APP_SETTINGS&&desk.section==SEC_CPU&&(key==HID_RIGHT||key==HID_LEFT||key==HID_M))return;
        if(id==APP_FILES&&browser.mode==FILE_LIST&&key==HID_DELETE)return;
    }
    if(key==HID_LEFT_GUI||key==HID_RIGHT_GUI||key==HID_MENU||((mods&MOD_CTRL)&&key==HID_ESC)){
        if(desk.menu==MENU_START)desk.menu=0;
        else popup(MENU_START,7,task_y,0);
        return;
    }
    if(mods&MOD_GUI){
        if(key==HID_D)conceal();
        if(key==HID_E)show_app(APP_FILES);
        if(key==HID_I)open_settings(SEC_SYSTEM);
        if(key==HID_R)show_app(APP_CONSOLE);
        if(id>=0&&key==HID_UP&&!desk.windows[id].full)win_action(id,WIN_MAXIMIZE);
        if(id>=0&&key==HID_DOWN)win_action(id,desk.windows[id].full?WIN_MAXIMIZE:WIN_MINIMIZE);
        return;
    }
    if(desk.menu){
        if(key==HID_ESC)desk.menu=0;
        if(key==HID_HOME)desk.item=0;
        if(key==HID_END)desk.item=menu_items()-1;
        if(key==HID_DOWN||key==HID_UP||key==HID_TAB)
            desk.item=(desk.item+menu_items()+((key==HID_UP||(key==HID_TAB&&(mods&MOD_SHIFT)))?-1:1))%menu_items();
        if(key==HID_ENTER||key==HID_KP_ENTER)menu_choose();
        return;
    }
    if(key==HID_F1){panel.identify=1;return;}
    if(key==HID_ESC&&panel.identify){panel.identify=0;return;}
    if((mods&MOD_ALT)&&key==HID_TAB){cycle_windows();return;}
    if((mods&MOD_ALT)&&key==HID_F4){if(id>=0)win_action(id,WIN_CLOSE);return;}
    if((mods&MOD_ALT)&&key==HID_SPACE&&id>=0){
        Bounds b=desk.windows[id].b;popup(MENU_WINDOW,b.x,b.y+TITLE_H,id);return;
    }
    if((mods&MOD_CTRL)&&key==HID_W&&id>=0){win_action(id,WIN_CLOSE);return;}
    if((mods&MOD_ALT)&&!(id==APP_FILES||id==APP_SETTINGS))return;
    if(key>=HID_F2&&key<=HID_F5){show_app(key-HID_F2);return;}
    if(key==HID_F6){open_settings(SEC_SYSTEM);return;}
    if(key==HID_F12){conceal();return;}
    if(id<0){
        if(key==HID_HOME)desk.icon=0;
        if(key==HID_END)desk.icon=APPS-1;
        if(key==HID_RIGHT||key==HID_LEFT||key==HID_DOWN||key==HID_UP||key==HID_TAB){
            int back=key==HID_LEFT||key==HID_UP||(key==HID_TAB&&(mods&MOD_SHIFT));
            desk.icon=desk.icon<0?(back?APPS-1:0):(desk.icon+APPS+(back?-1:1))%APPS;
        }
        if((key==HID_ENTER||key==HID_KP_ENTER||key==HID_SPACE)&&desk.icon>=0)show_app(desk.icon);
        if(key==HID_ESC)desk.icon=-1;
        return;
    }
    if(key==HID_F10){win_action(id,WIN_MAXIMIZE);return;}
    if(key==HID_F9){win_action(id,WIN_MINIMIZE);return;}
    app_key(id,key,mods);
}
