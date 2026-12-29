// Keep launch order stable for desktop shortcuts and the SSH command IDs.
enum { APP_FILES, APP_CONSOLE, APP_MONITOR, APP_SETTINGS, APP_NOTEPAD, APPS };
enum { SEC_SYSTEM,SEC_DISPLAY,SEC_NETWORK,SEC_STORAGE,SEC_CPU,SEC_USB,SEC_SOUND,SEC_WIFI,SEC_DEVICES,SEC_ABOUT,SECTIONS };

enum { ACT_CLOSE=100, ACT_OPEN, ACT_CREATE, ACT_RENAME, ACT_DELETE, ACT_PATH, ACT_SHORTCUT,
       ACT_REFRESH, ACT_UP, ACT_BACK, ACT_FORWARD, ACT_CLEAR, ACT_COPY, ACT_PASTE, ACT_SELECT };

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
