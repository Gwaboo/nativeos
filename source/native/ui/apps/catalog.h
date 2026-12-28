// Keep launch order stable for desktop shortcuts and the SSH command IDs.
enum { APP_FILES, APP_CONSOLE, APP_MONITOR, APP_SETTINGS, APP_NOTEPAD, APPS };
typedef struct {const char *name;unsigned color;Bounds initial;} App;
static const App apps[APPS]={
    [APP_FILES]   ={"Files",   0xffaf3c,{176,100,744,504}},
    [APP_CONSOLE] ={"Console", 0x79b5ff,{352,264,856,512}},
    [APP_MONITOR] ={"Monitor", 0x43ddba,{838,386,772,496}},
    [APP_SETTINGS]={"Settings",0xb8a0ff,{150,75,884,526}},
    [APP_NOTEPAD]={"Notepad", 0x86cff8,{305,156,806,532}}
};
enum { SEC_SYSTEM,SEC_DISPLAY,SEC_NETWORK,SEC_STORAGE,SEC_CPU,SEC_USB,SEC_DEVICES,SEC_ABOUT,SECTIONS };

// Explicit destinations may share an app instance. Opening an app ID alone
// restores that window without resetting its page.
enum { GO_HOME=APPS, GO_COMPUTER, GO_DESKTOP_DIR, GO_DESKTOP, GO_SETTINGS };
typedef struct { const char *label;int key,to; } Launcher;
static const Launcher launchers[]={
    {"Files",HID_F2,GO_HOME},{"Console",HID_F3,APP_CONSOLE},{"Monitor",HID_F4,APP_MONITOR},
    {"Settings",HID_F5,APP_SETTINGS},{"Notepad",HID_F7,APP_NOTEPAD},
    {"Computer",HID_F8,GO_COMPUTER},{"Show desktop",HID_F12,GO_DESKTOP}
};
enum { LAUNCHERS=sizeof launchers/sizeof launchers[0] };
