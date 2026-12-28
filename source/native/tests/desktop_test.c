// Host fixture. Same desktop and input path, isolated simulated hardware.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PANEL_TEST
#include "ui/panel.h"
static Panel panel;
#include "ui/desktop/desktop.h"
static unsigned tick=10000,media,opened,entry;
static unsigned long long ui_ms(void){return tick;}
static int ui_diagnostic(unsigned code,unsigned char *b,unsigned cap){return snprintf((char*)b,cap,"Device report %u",code);}
static int ui_frequency(unsigned n){desk.last_target=n;return 1;}
static void ui_metrics(void){desk.last_target=3100;browser_drives[0]=1;copy_text(desk.time,10,"14:36");}
static int ui_media(void){return media;}
int ws_idle(void){return !opened;}
static int root;
int ws_open(const char *s,unsigned flags,unsigned *h){
    if(opened)return 4;
    root=same_text(s,"/");entry=0;opened=*h=flags;return 0;
}
int ws_close(unsigned h){assert(h==opened);opened=0;return 0;}
int ws_next(unsigned h,char *name,unsigned *a){
    assert(h==64);
    const char *n[]={"workspace","efi","usb","Projects","Notes","Samples","README.txt"};
    if(entry>=(root?3:4))return 1;
    strcpy(name,n[entry+(root?0:3)]);a[0]=entry==3?124:0;a[1]=entry==3?0100644:0040755;a[2]=0;entry++;return 0;
}
int ws_stat(const char *s,unsigned h,unsigned *a){(void)s;(void)h;a[0]=a[2]=0;a[1]=0040755;return 0;}
int ws_change(unsigned op,const char *s,const char *t){(void)op;(void)s;(void)t;return 0;}
int ws_io(unsigned h,int wr,uint64_t off,uint8_t *b,unsigned n,unsigned *done){
    assert(h==1&&!wr&&!off&&n>5);memcpy(b,"hello",5);*done=5;return 0;
}
#ifdef PREVIEW
#include <png.h>
static void snap(const char *name){
    char path[240];snprintf(path,sizeof path,"build/desktop/%s.png",name);
    png_image img={.version=PNG_IMAGE_VERSION,.width=screen.width,.height=screen.height,.format=PNG_FORMAT_BGR};
    unsigned char *data=malloc(screen.width*screen.height*3);
    for(unsigned i=0;i<screen.width*screen.height;i++)memcpy(data+i*3,screen.pixels+i,3);
    assert(png_image_write_to_file(&img,path,0,data,0,NULL));free(data);
}
#else
#define snap(s) ((void)0)
#endif
static void key(int k,int mods){desktop_key(k,mods);desktop_tick();assert(panel_valid);}
static void pointer(int x,int y,int buttons){
    panel.pointer=1;panel.buttons=buttons;panel.mx=x*desktop_view.w/1600;panel.my=y*desktop_view.h/900;
    desktop_mouse(panel.mx,panel.my,buttons,0);desktop_tick();assert(panel_valid);
}
static void click(int x,int y){pointer(x,y,1);pointer(x,y,0);}
int main(int argc,char **argv){
    unsigned w=1920,h=1080;
    size_t bytes=w*h*4;
    uint32_t *base=calloc(1,bytes),*pixels=calloc(1,bytes),*copy=malloc(bytes),*arena=malloc(canvas_bytes());
    assert(base&&pixels&&copy&&arena);
    if(argc>=3&&!strcmp(argv[1],"--wallpaper")){
        FILE *f=fopen(argv[2],"rb");assert(f);
        assert(fread(base,1,bytes,f)==bytes&&fgetc(f)==EOF);fclose(f);
    }
    screen=(Display){pixels,w,h,w,0};canvas_init(arena);canvas_background(base);
    panel=(Panel){.phase=NET_ONLINE,.ssh=1,.ip=0xc0a801df,.mbps=1000,.mhz=2800,.temperature=42,
        .total={21462253568ULL,268419072,476452ULL<<20},.available={21462056960ULL,187248128,461829ULL<<20},
        .ram_free=4122326,.points=HISTORY,.drive={0,0,1},.state={0,0,3}};
    for(int i=0;i<HISTORY;i++){
        panel.ram[i]=4632+(i>24?8:0)+(i>=39&&i<48?6:0);
        panel.trace[0][i]=4+i%7+(i%13==0?36:0);
        panel.trace[1][i]=(i>8&&i<20)||(i>35&&i<48)?100:0;
        panel.trace[2][i]=i>23&&i<43?64:0;
        panel.trace[3][i]=i>45&&i<56?100:0;
    }
    desktop_start();desktop_draw();assert(panel_valid);
    memcpy(copy,pixels,bytes);snap("Desktop");
    writes=0;desktop_draw();assert(!writes);
    key(59,0);assert(foreground()==APP_FILES);snap("Files");
    key(40,0);key(81,0);key(81,0);key(81,0);key(40,0);assert(browser.mode==FILE_VIEW);
    key(41,0);key(62,0);assert(desktop_charts());snap("Settings");
    key(81,0);snap("Display");key(41,0);
    key(61,0);popup(MENU_START,7,task_y,0);desktop_draw();snap("Workspace");
    key(41,0);key(69,0);assert(!desktop_charts());
    assert(!memcmp(copy,pixels,w*(task_y*desktop_view.h/900)*4));
    key(69,0);key(41,0);key(41,0);assert(!memcmp(copy,pixels,bytes));
    click(48,39);assert(foreground()==APP_FILES);
    // Drag, resize, minimise, restore and maximise through actual HID paths.
    Window *f=desk.windows+APP_FILES;
    Bounds start=f->b;
    queue_input((UiInput){0,0,start.x+82,start.y+15,1,0});
    queue_input((UiInput){0,0,start.x+110,start.y+35,1,0});
    pointer(start.x+110,start.y+35,0);assert(abs(f->b.x-start.x-28)<=1&&abs(f->b.y-start.y-20)<=1);
    int rx=f->b.x+f->b.w-4,ry=f->b.y+f->b.h-4;
    pointer(rx,ry,1);pointer(rx+17,ry+20,1);pointer(rx+17,ry+20,0);
    assert(abs(f->b.w-start.w-17)<=1&&abs(f->b.h-start.h-20)<=1);
    key(66,0);assert(foreground()==-1);click(138,task_y+17);assert(foreground()==APP_FILES);
    key(67,0);assert(f->full);key(67,0);assert(!f->full);
    file_go("/");key(40,0);assert(same_text(browser.path,"/workspace"));
    key(80,0);assert(same_text(browser.path,"/"));key(79,0);assert(same_text(browser.path,"/workspace"));
    key(17,1);key(27,0);key(40,0);assert(same_text(browser.status,"Change saved"));
    key(76,0);assert(browser.mode==FILE_REMOVE);key(41,0);assert(browser.mode==FILE_LIST);
    file_go("/efi");key(17,1);assert(browser.mode==FILE_LIST);
    opened=1;file_list();assert(browser.count==0&&opened==1);opened=0;
    media++;desktop_tick();assert(same_text(browser.path,"/"));
    key(60,0);key(11,0);key(8,0);key(15,0);key(19,0);key(40,0);
    assert(same_text(term.previous,"help"));snap("Console");
    key(61,0);key(62,0);key(63,0);assert(foreground()==APP_SETTINGS);
    for(int i=0;i<6;i++){assert(desk.section==i);key(81,0);}
    key(81,0);key(22,0);assert(desk.solid);key(4,0);assert(!desk.solid);
    key(63,0);key(43,4);assert(foreground()!=APP_SETTINGS);
    key(61,4);assert(!desk.windows[APP_MONITOR].visible);
    key(69,0);pointer(450,450,2);pointer(450,450,0);
    assert(desk.menu==MENU_DESK);key(40,0);assert(desk.section==1);
    key(41,0);key(41,1);assert(desk.menu==MENU_START);key(41,0);
    for(int i=0;i<4;i++)show_app(i);
    select_section(0);
    // Simultaneous maximal visible lines, long names and all five plots.
    for(int i=0;i<96;i++)terminal_line("abcdefghijklmnopqrstuvwxyz1234567890abcdefghijklmnopqrstuvwxyz1234567890");
    browser.count=16;browser.mode=FILE_LIST;
    for(int i=0;i<16;i++)memset(browser.items[i].name,'i',255),browser.items[i].name[255]=0;
    for(int i=0;i<4;i++)desk.windows[i].b=(Bounds){1,1,desktop_width-2,task_y-3};
    memset(browser.path,'i',PATH_CAP-1);browser.path[PATH_CAP-1]=0;
    memset(term.input,'i',73);term.input[73]=0;
    panel.points=61;popup(MENU_START,7,task_y,0);desktop_draw();assert(panel_valid);
    for(int i=0;i<FILE_LINES;i++)memset(browser.preview[i],'i',72),browser.preview[i][72]=0;
    browser.lines=FILE_LINES;browser.mode=FILE_VIEW;desktop_draw();assert(panel_valid);
    printf("Stress frame %u commands, %u layers\n",recording->used,recording->nlayers);
    // Reject an oversized frame without modifying the visible image.
    writes=0;begin_frame();
    for(unsigned i=0;i<=MAX_OPS;i++)box(0,0,12,12,FG);
    assert(!present_frame(0,raster_span)&&!writes);
    assert(!desk.errors);printf("PASS shared app windows, desktop restoration and file preview. Canvas %zu B\n",sizeof(Canvas));
    free(arena);free(base);free(copy);free(pixels);
}
