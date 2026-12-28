// UI state belongs to core 0. Only consume HID events outside the USB driver.
enum { APP_FILES, APP_CONSOLE, APP_MONITOR, APP_SETTINGS, APPS };
enum { WIN_MIN_W=732, WIN_MIN_H=472, TITLE_H=28, NAV_H=38, SIDE=176,
       CONTENT_Y=TITLE_H+NAV_H, LIST_Y=CONTENT_Y+39, BAR_H=33 };
enum { DESK_BG=0x121728, DESK_BAR=0x1b2237, DESK_EDGE=0x37445d, DESK_SEL=0x303958,
       DESK_ACCENT=0xffbe88, DESK_DIM=0xa7b5ce };
// Use one compact density for windows, the controls and pointer targeting.
static Damage desktop_view;
static int desktop_width,desktop_height,task_y;
static int grid_x(int x){return (int)(((uint64_t)(x+1)*1600-1)/desktop_view.w);}
static int grid_y(int y){return (int)(((uint64_t)(y+1)*900-1)/desktop_view.h);}
typedef struct { int x,y,w,h; } Bounds;
typedef struct { Bounds b,restore; int visible,minimized,full; } Window;
typedef struct { int key,mods,x,y,buttons,wheel; } UiInput;
enum { MENU_NONE, MENU_START, MENU_DESK, MENU_FILE, MENU_WINDOW, MENU_FOLDER };
enum { DRAG_NONE,DRAG_MOVE,DRAG_SIZE,DRAG_SCROLL };
static const char *const names[]={"Files","Console","Monitor","Settings"};
static const unsigned shades[]={0xffaf3c,0x79b5ff,0x43ddba,0xb8a0ff};
static const char *const sections[]={"System","Display","Network","Storage","Processor","USB"};
static struct {
    Window windows[APPS];
    int order[APPS],menu,menu_x,menu_y,item,drag,owner,grab_x,grab_y,buttons;
    int section,last_section,next_section,solid,clock_off,dirty,requested;
    int last_target,showing;
    int errors,events,drops,full_mask,locks,icon,key_test;
    char held_keys[180];
    char time[10],usb[8][64];
    unsigned devices,rx,tx,acks,up;
    const uint32_t *wall;
    UiInput queue[48];
    unsigned head,tail;
    unsigned long long last_click;
    int last_win,last_row;
} desk;

static int clamp_value(int a,int lo,int hi){return a<lo?lo:a>hi?hi:a;}
static int hit(int x,int y,int a,int b,int w,int h){return x>=a&&x<a+w&&y>=b&&y<b+h;}
static int same_text(const char *a,const char *b){
    while(*a&&*a==*b){a++;b++;}return *a==*b;
}
static int begins(const char *s,const char *p){
    while(*p&&*p==*s){p++;s++;}return !*p;
}
static unsigned str_count(const char *s){unsigned n=0;while(s[n])n++;return n;}
static char *copy_text(char *dst,unsigned cap,const char *s){
    if(!cap)return dst;
    while(*s&&--cap)*dst++=*s++;
    *dst=0;return dst;
}
static void ui_ip(char *s){
    static const char *const phase[]={"Starting","No link","DHCP offer","DHCP request","DHCP retry","","No adapter"};
    if(panel.phase!=NET_ONLINE){append_text(s,phase[panel.phase]);return;}
    for(int i=3;i>=0;i--){s=number(s,(panel.ip>>(8*i))&255);if(i)*s++='.';}
}
static int shown(int i){
    return i>=0&&i<APPS&&desk.windows[i].visible&&!desk.windows[i].minimized;
}
static int foreground(void){
    for(int j=APPS-1;j>=0;j--)if(shown(desk.order[j]))return desk.order[j];
    return -1;
}
static int desktop_charts(void){
    for(int j=APPS-1;j>=0;j--){
        int a=desk.order[j];
        if(!shown(a))continue;
        if(a==APP_MONITOR)return 1;
        if(desk.windows[a].full)break;
    }
    return 0;
}
static void show_app(int);
static void desktop_draw(void);
static void desktop_start(void);
static unsigned long long ui_ms(void);
static void ui_metrics(void);
static int ui_keys(char *out);
static int ui_diagnostic(unsigned code,unsigned char *buf,unsigned cap);
static int ui_frequency(unsigned target);
static int ui_media(void);
static void open_settings(int n){
    if(n!=desk.section){desk.last_section=desk.section;desk.section=n;desk.next_section=-1;}
    show_app(APP_SETTINGS);
}
static void select_section(int n){
    if(n>=0&&n<6&&n!=desk.section){
        desk.last_section=desk.section;desk.section=n;desk.next_section=-1;
    }
}
static void change_wall(int solid){
    desk.solid=solid||!desk.wall;
    canvas_background(desk.solid?NULL:desk.wall);
}
static char hid_char(unsigned k,unsigned mods){
    int shift=mods&34;
    if(k>=4&&k<=29)return ((!!shift^!!(desk.locks&2))?'A':'a')+k-4;
    if(k>=30&&k<=39)return (shift?"!@#$%^&*()":"1234567890")[k-30];
    if(k>=84&&k<=87)return "/*-+"[k-84];
    if(k>=89&&k<=99)return "1234567890."[k-89];
    if(k==100)return shift?'|':92;
    if(k==103)return '=';
    if(k>=44&&k<=56)return (shift?" _+{}|~:\"~<>?":" -=[]\\#;'`,./")[k-44];
    return 0;
}
#include "edit.h"
static void queue_input(UiInput e){
    unsigned next=(desk.tail+1)%48;
    if(!e.key&&!e.wheel&&desk.head!=desk.tail){
        UiInput *p=desk.queue+(desk.tail+47)%48;
        // Keep the original press and release coordinates when a batch
        // contains motion as well as a button transition.
        unsigned prior=(desk.tail+46)%48;
        int stable=(desk.head+1)%48==desk.tail ? desk.buttons==p->buttons :
            !desk.queue[prior].key&&desk.queue[prior].buttons==p->buttons;
        if(stable&&!p->key&&!p->wheel&&p->buttons==e.buttons){*p=e;return;}
    }
    if(next==desk.head){desk.drops++;desk.buttons=desk.drag=0;desk.head=desk.tail;}
    desk.queue[desk.tail]=e;desk.tail=next;
}
static void desktop_key(unsigned key,unsigned mods){queue_input((UiInput){.key=key,.mods=mods});}
static void desktop_mouse(int x,int y,int buttons,int wheel){
    queue_input((UiInput){0,0,grid_x(x),grid_y(y),buttons,wheel});
}
