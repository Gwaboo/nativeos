enum {
    NOTE_CMD_NEW,NOTE_CMD_OPEN,NOTE_CMD_SAVE,NOTE_CMD_SAVE_AS,NOTE_CMD_EXIT,
    NOTE_CMD_CUT,NOTE_CMD_COPY,NOTE_CMD_PASTE,NOTE_CMD_DELETE,NOTE_CMD_SELECT,
    NOTE_CMD_ZOOM_IN,NOTE_CMD_ZOOM_OUT,NOTE_CMD_ZOOM_RESET,NOTE_CMD_HELP,NOTE_CMD_ABOUT,
    NOTE_CMD_RUN,NOTE_CMD_GUIDE,NOTE_CMD_TINY,NOTE_CMD_X64,NOTE_CMD_BUILD
};
static const MenuEntry note_file_menu[]={
    {"New","Ctrl+N",NOTE_CMD_NEW},{"Open...","Ctrl+O",NOTE_CMD_OPEN},
    {"Save","Ctrl+S",NOTE_CMD_SAVE},{"Save As...","Ctrl+Shift+S",NOTE_CMD_SAVE_AS},
    {"Exit","Alt+F4",NOTE_CMD_EXIT}
};
static const MenuEntry note_edit_menu[]={
    {"Cut","Ctrl+X",NOTE_CMD_CUT},{"Copy","Ctrl+C",NOTE_CMD_COPY},
    {"Paste","Ctrl+V",NOTE_CMD_PASTE},{"Delete","Del",NOTE_CMD_DELETE},
    {"Select All","Ctrl+A",NOTE_CMD_SELECT}
};
static const MenuEntry note_view_menu[]={
    {"Zoom In","Ctrl++",NOTE_CMD_ZOOM_IN},{"Zoom Out","Ctrl+-",NOTE_CMD_ZOOM_OUT},
    {"Reset Zoom","Ctrl+0",NOTE_CMD_ZOOM_RESET}
};
static const MenuEntry note_run_menu[]={
    {"Run C subset","F5",NOTE_CMD_RUN},
#ifdef NATIVE_TINYCC
    {"Run with TinyCC","",NOTE_CMD_TINY},
#ifdef NATIVE_X64_HOST
    {"Run x86-64","",NOTE_CMD_X64},
#endif
    {"Build .nx64...","",NOTE_CMD_BUILD},
#endif
    {"Supported C syntax","",NOTE_CMD_GUIDE}
};
static const MenuEntry note_help_menu[]={
    {"Keyboard Shortcuts","",NOTE_CMD_HELP},{"About Native","",NOTE_CMD_ABOUT}
};
static const MenuGroup note_groups[]={
    MENU_GROUP("File",HID_F,49,note_file_menu),MENU_GROUP("Edit",HID_E,54,note_edit_menu),
    MENU_GROUP("View",HID_V,60,note_view_menu),MENU_GROUP("Run",HID_R,54,note_run_menu),
    MENU_GROUP("Help",HID_H,58,note_help_menu)
};
static void note_command(int command){
#ifdef NATIVE_STORE_COMPILER_H
    if(!tiny_installed&&(command==NOTE_CMD_TINY||command==NOTE_CMD_X64||command==NOTE_CMD_BUILD)){
        note_status("Install TinyCC from Store.");
        return;
    }
#endif
    switch(command){
    case NOTE_CMD_EXIT:win_action(APP_NOTEPAD,WIN_CLOSE);break;
    case NOTE_CMD_CUT:note_key(HID_X,MOD_CTRL);break;
    case NOTE_CMD_COPY:note_key(HID_C,MOD_CTRL);break;
    case NOTE_CMD_PASTE:note_key(HID_V,MOD_CTRL);break;
    case NOTE_CMD_DELETE:note_key(HID_DELETE,0);break;
    case NOTE_CMD_SELECT:note_key(HID_A,MOD_CTRL);break;
    case NOTE_CMD_ZOOM_IN:note_zoom(2);break;
    case NOTE_CMD_ZOOM_OUT:note_zoom(-2);break;
    case NOTE_CMD_ZOOM_RESET:note_zoom(0);break;
    case NOTE_CMD_RUN:note_run();break;
#ifdef NATIVE_TINYCC
    case NOTE_CMD_TINY:note_tiny_run(NOTE_RV64);break;
#ifdef NATIVE_X64_HOST
    case NOTE_CMD_X64:note_tiny_run(NOTE_X64);break;
#endif
    case NOTE_CMD_BUILD:note_save_prompt(1);break;
#endif
    case NOTE_CMD_GUIDE:pad.prompt=NOTE_C_GUIDE;break;
    case NOTE_CMD_HELP:pad.prompt=NOTE_HELP;break;
    case NOTE_CMD_ABOUT:nav_open(GO_SETTINGS+SEC_ABOUT);break;
    default:note_action(command);break;
    }
}
static const MenuBar note_menus=MENU_MODEL(note_groups,note_command);
static const char *note_title(char *title){
    const char *name=*pad.path?pad.path:"Untitled";
    for(const char *s=name;*s;s++)if(*s=='/')name=s+1;
    char *p=title;
    if(pad.dirty)*p++='*';
    if(str_count(name)>45){p=append_text(p,"...");name+=str_count(name)-42;}
    append_text(append_text(p,name)," - Notepad");
    return title;
}
