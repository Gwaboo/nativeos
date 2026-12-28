// Keep launch order stable for desktop shortcuts and the SSH command IDs.
enum { APP_FILES, APP_CONSOLE, APP_MONITOR, APP_SETTINGS, APPS };
typedef struct {const char *name;unsigned color;Bounds initial;} App;
static const App apps[APPS]={
    [APP_FILES]   ={"Files",   0xffaf3c,{176,100,744,504}},
    [APP_CONSOLE] ={"Console", 0x79b5ff,{352,264,856,512}},
    [APP_MONITOR] ={"Monitor", 0x43ddba,{838,386,772,496}},
    [APP_SETTINGS]={"Settings",0xb8a0ff,{150,75,884,526}}
};
enum { SEC_SYSTEM,SEC_DISPLAY,SEC_NETWORK,SEC_STORAGE,SEC_CPU,SEC_USB,SEC_ABOUT,SECTIONS };
