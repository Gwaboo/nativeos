// A file of the same name is never presumed to be Native's configuration.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "filesystem/volume.h"
#include "drivers/gpu/output.h"
#include "../../../display/canvas.h"
#include "ui/adapters/displays.h"
static struct {Display mode;} gpu_fb[DISPLAY_MAX];
static unsigned gpu_count=2;
#include "drivers/gpu/layout.h"
static int ui_arrange(const UiMonitor *p,unsigned count){return apply_layout(&connected,p,count);}
static void ui_detect(void){}
static struct {unsigned scale;const char *message;} displays;
static struct {unsigned borrowed;} desk;
static uint8_t disk[512];
static unsigned size,opened,locked,written;
static int ws_idle(void){return !opened;}
void ws_save_begin(void){assert(!locked++);}
void ws_save_end(void){assert(locked--==1);}
static int ws_stat(const char *path,unsigned h,unsigned *a){
    assert(!strcmp(path,"/workspace/.native-display")&&!h);
    a[0]=size;a[1]=0100644;a[2]=0;
    return size?0:2;
}
static int ws_open(const char *path,unsigned flags,unsigned *h){
    assert(!opened&&!strcmp(path,"/workspace/.native-display"));
    assert(flags==1||(locked&&flags==(size?2:42)));
    *h=opened=flags;return 0;
}
static int ws_close(unsigned h){assert(opened==h);opened=0;return 0;}
static int ws_io(unsigned h,int writing,uint64_t pos,uint8_t *b,unsigned n,unsigned *done){
    assert(opened==h&&!pos&&n<=sizeof disk);
    if(writing){assert(locked);memcpy(disk,b,n);size=n;written++;}
    else{assert(h==1&&n==size);memcpy(b,disk,n);}
    *done=n;return 0;
}
#define eq same_bytes
#include "ui/adapters/display_store.h"
int main(void){
    gpu_fb[0].mode=(Display){NULL,1920,1080,1920,0};
    gpu_fb[1].mode=(Display){NULL,1280,720,1280,0};
    connected=(MonitorList){.count=2,.index={0,1},.monitors={
        {.id=17,.width=1920,.height=1080,.selectable=1,.active=1,.x=-1920},
        {.id=18,.width=1280,.height=720,.selectable=1,.active=1,.primary=1}}};
    assert(!load_display());displays.scale=125;
    save_display();save_display();
    assert(!displays.message&&written==1&&!locked&&!opened);
    saved_display=(DisplayPreferences){0};
    displays.scale=100;
    connected.monitors[0].primary=1;connected.monitors[1].primary=0;
    assert(load_display()&&recall_display(&connected));
    assert(outputs.primary==1&&displays.scale==125&&connected.monitors[0].x==-1920);
    unsigned rev=ui_display_revision();
    saved_display.entries[0].x=1;
    assert(!recall_display(&connected)&&ui_display_revision()==rev);
    saved_display.entries[0].id=19;
    assert(!recall_display(&connected));
    disk[2]^=1;assert(!load_display());
    save_display();assert(displays.message&&written==1);
    memset(disk,7,sizeof disk);size=sizeof disk;
    save_display();assert(displays.message&&written==1&&disk[0]==7&&!locked&&!opened);
    puts("PASS primary, scale and placement restore, damaged file and unrelated file rejection");
}
