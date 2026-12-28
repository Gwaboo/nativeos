// Each app supplies menu data. No app draws a menu or tests a menu hit.
enum { ACT_CLOSE=100, ACT_OPEN, ACT_CREATE, ACT_RENAME, ACT_DELETE, ACT_PATH, ACT_SHORTCUT,
       ACT_REFRESH, ACT_UP, ACT_BACK, ACT_FORWARD, ACT_CLEAR, ACT_COPY, ACT_PASTE, ACT_SELECT };
static void window_command(int cmd){
    int id=foreground();
    if(id<0)return;
    if(cmd<ACT_CLOSE){nav_open(cmd);return;}
    if(cmd==ACT_CLOSE){win_action(id,WIN_CLOSE);return;}
    if(id==APP_CONSOLE){
        switch(cmd){
        case ACT_CLEAR:terminal_key(HID_L,MOD_CTRL);break;
        case ACT_COPY:terminal_key(HID_C,MOD_CTRL);break;
        case ACT_PASTE:terminal_key(HID_V,MOD_CTRL);break;
        case ACT_SELECT:terminal_key(HID_A,MOD_CTRL);break;
        }
        return;
    }
    if(id==APP_SETTINGS){
        if(cmd==ACT_BACK||cmd==ACT_FORWARD)settings_history(cmd==ACT_FORWARD);
        return;
    }
    if(id!=APP_FILES)return;
    switch(cmd){
    case ACT_OPEN:if(browser.mode==FILE_LIST)file_open();else file_up();break;
    case ACT_CREATE:file_prompt(FILE_MKDIR);break;
    case ACT_RENAME:file_prompt(FILE_RENAME);break;
    case ACT_DELETE:file_prompt(FILE_REMOVE);break;
    case ACT_PATH:file_prompt(FILE_PATH);break;
    case ACT_SHORTCUT:
        if(same_text(browser.path,TRASH_PATH))move_home();
        else file_shortcut();
        break;
    case ACT_REFRESH:file_list();break;
    case ACT_UP:file_up();break;
    case ACT_BACK:case ACT_FORWARD:file_history(cmd==ACT_FORWARD?1:-1);break;
    }
}
static const MenuEntry simple_file[]={{"Close","Ctrl+W",ACT_CLOSE}};
static const MenuEntry common_help[]={{"About Native","",GO_SETTINGS+SEC_ABOUT}};
static const MenuEntry browser_file[]={
    {"Open","Enter",ACT_OPEN},{"New Folder...","Ctrl+N",ACT_CREATE},{"Close","Ctrl+W",ACT_CLOSE}
};
static const MenuEntry drive_file[]={
    {"Open","Enter",ACT_OPEN},{"Close","Ctrl+W",ACT_CLOSE}
};
static const MenuEntry browser_edit[]={
    {"Edit Path...","Ctrl+L",ACT_PATH},{"Rename...","Ctrl+E",ACT_RENAME},
    {"Delete...","Del",ACT_DELETE},{"Desktop Shortcut","",ACT_SHORTCUT}
};
static const MenuEntry external_edit[]={
    {"Edit Path...","Ctrl+L",ACT_PATH},{"Rename...","Ctrl+E",ACT_RENAME},{"Delete...","Del",ACT_DELETE}
};
static const MenuEntry trash_edit[]={
    {"Edit Path...","Ctrl+L",ACT_PATH},{"Move to Home","",ACT_SHORTCUT},{"Delete...","Del",ACT_DELETE}
};
static const MenuEntry drive_edit[]={{"Edit Path...","Ctrl+L",ACT_PATH}};
static const MenuEntry browser_view[]={
    {"Home","F2",GO_HOME},{"Computer","F8",GO_COMPUTER},{"Back","Alt+Left",ACT_BACK},
    {"Forward","Alt+Right",ACT_FORWARD},{"Up","Alt+Up",ACT_UP},{"Refresh","Ctrl+R",ACT_REFRESH}
};
static const MenuEntry system_view[]={
    {"System","F6",GO_SETTINGS+SEC_SYSTEM},{"Display","",GO_SETTINGS+SEC_DISPLAY},
    {"Network","",GO_SETTINGS+SEC_NETWORK},{"Storage","",GO_SETTINGS+SEC_STORAGE},
    {"Processor","",GO_SETTINGS+SEC_CPU},{"USB","",GO_SETTINGS+SEC_USB},
    {"Device Manager","",GO_SETTINGS+SEC_DEVICES},{"Monitor","F4",APP_MONITOR}
};
static const MenuEntry console_edit[]={
    {"Copy","Ctrl+C",ACT_COPY},{"Paste","Ctrl+V",ACT_PASTE},
    {"Select All","Ctrl+A",ACT_SELECT},{"Clear","Ctrl+L",ACT_CLEAR}
};
static const MenuEntry app_view[]={
    {"Home","F2",GO_HOME},{"Computer","F8",GO_COMPUTER},{"Monitor","F4",APP_MONITOR},
    {"Settings","F5",APP_SETTINGS},{"Notepad","F7",APP_NOTEPAD}
};
#define FILE_GROUP(a) MENU_GROUP("File",HID_F,49,a)
#define EDIT_GROUP(a) MENU_GROUP("Edit",HID_E,54,a)
#define VIEW_GROUP(a) MENU_GROUP("View",HID_V,60,a)
#define HELP_GROUP MENU_GROUP("Help",HID_H,58,common_help)
static const MenuGroup file_groups[]={FILE_GROUP(browser_file),EDIT_GROUP(browser_edit),VIEW_GROUP(browser_view),HELP_GROUP};
static const MenuGroup external_groups[]={FILE_GROUP(browser_file),EDIT_GROUP(external_edit),VIEW_GROUP(browser_view),HELP_GROUP};
static const MenuGroup trash_groups[]={FILE_GROUP(browser_file),EDIT_GROUP(trash_edit),VIEW_GROUP(browser_view),HELP_GROUP};
static const MenuGroup drive_groups[]={FILE_GROUP(drive_file),EDIT_GROUP(drive_edit),VIEW_GROUP(browser_view),HELP_GROUP};
static const MenuGroup settings_groups[]={FILE_GROUP(simple_file),VIEW_GROUP(system_view),HELP_GROUP};
static const MenuGroup console_groups[]={FILE_GROUP(simple_file),EDIT_GROUP(console_edit),VIEW_GROUP(app_view),HELP_GROUP};
#undef HELP_GROUP
#undef VIEW_GROUP
#undef EDIT_GROUP
#undef FILE_GROUP
static const MenuBar files_menus=MENU_MODEL(file_groups,window_command);
static const MenuBar drives_menus=MENU_MODEL(drive_groups,window_command);
static const MenuBar external_menus=MENU_MODEL(external_groups,window_command);
static const MenuBar trash_menus=MENU_MODEL(trash_groups,window_command);
static const MenuBar system_menus=MENU_MODEL(settings_groups,window_command);
static const MenuBar console_menus=MENU_MODEL(console_groups,window_command);
