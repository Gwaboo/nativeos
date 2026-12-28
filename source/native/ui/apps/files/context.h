// No mutation commands in a read-only folder. The filesystem checks
// access and revision again when a dialog is confirmed.
static Popup file_popup(int menu){
    static const MenuEntry empty[]={ITEM("Refresh",ACT_REFRESH)};
    static const MenuEntry drive[]={ITEM("Open",ACT_OPEN),ITEM("Refresh",ACT_REFRESH)};
    static const MenuEntry folder_menu[]={
        ITEM("Refresh",ACT_REFRESH),ITEM("New folder",ACT_CREATE),ITEM("Up",ACT_UP)
    };
    static const MenuEntry readonly_folder[]={ITEM("Refresh",ACT_REFRESH),ITEM("Up",ACT_UP)};
    static const MenuEntry trash[]={
        ITEM("Open",ACT_OPEN),ITEM("Move to Home",ACT_SHORTCUT),ITEM("Delete...",ACT_DELETE),
        ITEM("Refresh",ACT_REFRESH)
    };
    #define FILE_ACTIONS ITEM("Open",ACT_OPEN),ITEM("New folder",ACT_CREATE),ITEM("Rename",ACT_RENAME), \
                         ITEM("Delete...",ACT_DELETE),ITEM("Refresh",ACT_REFRESH)
    static const MenuEntry home[]={FILE_ACTIONS,ITEM("Desktop shortcut",ACT_SHORTCUT)};
    static const MenuEntry external[]={FILE_ACTIONS};
    #undef FILE_ACTIONS
    int kind=files_context_kind();
    if(menu==MENU_EMPTY)return POPUP(empty,file_command);
    if(menu==MENU_FOLDER)return kind==FILES_BROWSE?POPUP(readonly_folder,file_command):POPUP(folder_menu,file_command);
    if(menu==MENU_DRIVE)return POPUP(drive,file_command);
    if(menu!=MENU_FILE)return (Popup){0};
    if(kind==FILES_BROWSE)return POPUP(drive,file_command);
    if(kind==FILES_TRASH)return POPUP(trash,file_command);
    return kind==FILES_HOME?POPUP(home,file_command):POPUP(external,file_command);
}
