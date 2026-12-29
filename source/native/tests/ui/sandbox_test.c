// Exercise the local Console, workspace adapter, renderer and real timer
// queue. All file operations are against a controlled in-memory document.
#include <stdint.h>
typedef uint32_t UINT32;
typedef uint64_t UINT64;
#include "core/timers/tsc.h"
static uint64_t now;
static uint64_t ordered_time(void){return now;}
static void timer_rearm(void){}
#include "core/timers/timer.h"
#define DOCUMENT_TEST
static unsigned pause_now;
#define DISPLAY_WAKE() pause_now
#define DISPLAY_DUE() 0
#include "desktop_fixture.h"

static uint8_t file[NAPP_SOURCE+1];
static unsigned size,reads,changed,short_read,revision;
unsigned ws_revision(unsigned i){return i?0:revision;}
int ws_idle(void){return !opened;}
int volume_space(unsigned i,uint64_t *total,uint64_t *space){
    (void)i;*total=*space=0;return 0;
}
int ws_stat(const char *path,unsigned h,unsigned *a){
    assert(!desk.borrowed&&!path&&h&&h==opened);
    a[0]=size;a[1]=0100644;a[2]=0;return 0;
}
int ws_open(const char *path,unsigned flags,unsigned *h){
    assert(!opened&&flags==1&&under_path(path,HOME_PATH));
    if(strcmp(path,"/workspace/score.napp")&&strcmp(path,"/workspace/Demo.txt"))return 2;
    opened=*h=1;return 0;
}
int ws_io(unsigned h,int write,uint64_t pos,uint8_t *b,unsigned n,unsigned *done){
    assert(h==opened&&opened&&!write&&!pos&&n>=size);
    memcpy(b,file,size);*done=size-short_read;reads++;revision+=changed;return 0;
}
int ws_close(unsigned h){assert(h&&h==opened);opened=0;return 0;}
int ws_change(unsigned op,const char *s,const char *t){(void)op;(void)s;(void)t;abort();}
int ws_next(unsigned h,char *name,unsigned *a){(void)h;(void)name;(void)a;abort();}

static void command(const char *s){
    nav_open(APP_CONSOLE);
    assert(strlen(s)<sizeof term.input);
    strcpy(term.input,s);terminal_run();assert(!opened);
}
static void check_parser(void){
    NappProgram p;NappState state={0};NappResult result;
    const char *bad[]={
        "NAPP 2","NAPP 1\ntitle X\nline 1 {8}\non open\nstop",
        "NAPP 1\ntitle X\nline 1 {\non open\nstop",
        "NAPP 1\ntitle X\nline 1 A\nline 1 B\non open\nstop",
        "NAPP 1\ntitle X\nline 1 A\non timer\nstop",
        "NAPP 1\ntitle X\nline 1 A\non open\nstop\non open\nstop"
    };
    for(unsigned i=0;i<sizeof bad/sizeof *bad;i++)
        assert(napp_parse(&p,(const uint8_t *)bad[i],strlen(bad[i])));
    const char *badop[]={"call 0","set r8 1","add r1 4294967296","copy r0 r9","mod r0 0",
        "after 0","after 49","after 3600001","after 100","ifzero r0 0","ifzero r1 1",
        "sub r0 -1","seconds r3 stray","stop extra","on bogus","jump 0",""};
    char src[512];
    for(unsigned i=0;i<sizeof badop/sizeof *badop;i++){
        snprintf(src,sizeof src,"NAPP 1\ntitle X\nline 1 v\non open\n%s",badop[i]);
        assert(napp_parse(&p,(const uint8_t *)src,strlen(src)));
    }
    strcpy(src,"NAPP 1\ntitle X\nline 1 v\non open\n");
    for(unsigned i=0;i<NAPP_BUDGET;i++)strcat(src,"add r0 1\n");
    assert(!napp_parse(&p,(const uint8_t *)src,strlen(src)));
    assert(!napp_event(&p,&state,NA_OPEN,0,&result)&&state.r[0]==NAPP_BUDGET);
    strcat(src,"add r0 1\n");
    assert(napp_parse(&p,(const uint8_t *)src,strlen(src)));
    assert(napp_parse(&p,file,NAPP_SOURCE+1)&&napp_parse(&p,file,0));
    static const uint8_t good[]="NAPP 1\r\ntitle Safe\nline 1 {0}\non open\nset r0 4294967295\n"
        "add r0 2\nmul r0 7\nmod r0 5\ncopy r1 r0\non right\nstop";
    assert(!napp_parse(&p,good,sizeof good-1));
    assert(!napp_event(&p,&state,NA_OPEN,0,&result)&&state.r[0]==2&&state.r[1]==2);
    assert(napp_event(&p,&state,NA_RIGHT,0,&result)==1);
    assert(napp_event(&p,&state,NA_EVENTS,0,&result)<0);
    p.block[NA_OPEN].count=NAPP_BUDGET+1;
    assert(napp_event(&p,&state,NA_OPEN,0,&result)<0);
    for(unsigned i=0;i<sizeof good-1;i++){
        memcpy(file,good,sizeof good);
        file[i]=0;
        assert(napp_parse(&p,file,sizeof good-1));
    }
    // A mutation may be another legal program. Every accepted variant
    // still has a bounded event span and a bounded text expansion.
    memcpy(file,sandbox_example,sizeof sandbox_example);
    for(unsigned i=0;i<sizeof sandbox_example-1;i++){
        uint8_t saved=file[i];
        for(unsigned byte=0;byte<256;byte++){
            file[i]=byte;
            if(napp_parse(&p,file,sizeof sandbox_example-1))continue;
            state=(NappState){0};
            for(unsigned e=0;e<NA_EVENTS;e++){
                assert(napp_event(&p,&state,e,UINT32_MAX,&result)>=0);
                assert(result.alarm!=1||(result.ms>=NAPP_MIN_MS&&result.ms<=NAPP_MAX_MS));
            }
            for(unsigned j=0;j<NAPP_ROWS;j++){
                char text[NAPP_TEXT+1];
                napp_format(text,p.line[j],&state);assert(strlen(text)<=NAPP_TEXT);
            }
        }
        file[i]=saved;
    }
}
static void check_app(void){
    command("app edit");assert(pad.dirty&&!strcmp(pad.text,sandbox_example));
    strcpy(pad.text,"Keep this change");command("app edit");assert(!strcmp(pad.text,"Keep this change"));
    now=UINT64_MAX-hz+1;
    command("app example");
    assert(foreground()==APP_SANDBOX&&sandbox_ready()&&!timers.head);
    sandbox_dispatch();
    assert(sandbox.state.r[0]==60&&timers.head==&sandbox.alarm&&!sandbox.alarm.due);
    sandbox_snapshot();assert(!strcmp(sandbox_view.line[1],"60 s"));
    live_frames=1;body_row=0;begin_frame();pause_now++;
    assert(!draw_sandbox(apps[APP_SANDBOX].initial));
    now=0;assert(timer_dispatch(now)==TIMER_RAN&&sandbox.due&&!timers.head);
    sandbox_dispatch();
    assert(sandbox.state.r[0]==59&&!strcmp(sandbox_view.line[1],"60 s"));
    frame_work.cursor.wake=pause_now;
    assert(draw_sandbox(apps[APP_SANDBOX].initial)&&!recording->failed);live_frames=body_row=0;
    sandbox_snapshot();assert(!strcmp(sandbox_view.line[1],"59 s"));
    key_event(HID_SPACE,0);sandbox_dispatch();assert(!timers.head&&!sandbox.armed);
    key_event(HID_SPACE,0);sandbox_dispatch();assert(sandbox.armed);
    key_event(HID_ENTER,0);sandbox_dispatch();assert(sandbox.state.r[0]==60);
    command("app run /workspace/../score.napp");command("app run /efi/score.napp");
    command("app run /workspace/score.elf");assert(!reads);
    size=NAPP_SOURCE+1;command("app run /workspace/score.napp");assert(!reads);
    size=5;memcpy(file,"oops!",5);command("app run /workspace/score.napp");
    assert(reads==1&&sandbox.state.r[0]==60&&sandbox.armed);
    FILE *f=fopen("apps/examples/score.napp","rb");assert(f);
    size=fread(file,1,sizeof file,f);assert(feof(f)&&size&&size<=NAPP_SOURCE);fclose(f);
    changed=1;command("app run /workspace/score.napp");changed=0;
    short_read=1;command("app run /workspace/Demo.txt");short_read=0;
    assert(sandbox.state.r[0]==60&&sandbox.armed);
    now=sandbox.alarm.due;assert(timer_dispatch(now)==TIMER_RAN&&sandbox.due);
    command("app run /workspace/score.napp");
    assert(sandbox.opening&&!sandbox.due&&!sandbox.state.r[0]&&foreground()==APP_SANDBOX);
    memset(file,0,sizeof file);sandbox_dispatch();
    assert(!strcmp(sandbox.program.title,"Task counter"));
    key_event(HID_DOWN,0);sandbox_dispatch();assert(!sandbox.state.r[0]);
    for(unsigned i=0;i<SANDBOX_KEYS+3;i++)key_event(HID_UP,0);
    assert(sandbox.dropped==3&&sandbox.count==SANDBOX_KEYS);
    while(sandbox_ready())sandbox_dispatch();
    assert(sandbox.state.r[0]==SANDBOX_KEYS);
    now+=hz*4;
    assert(timer_dispatch(now)==TIMER_RAN);sandbox_dispatch();
    assert(sandbox.state.r[1]==4&&sandbox.armed);
    key_event(HID_F9,0);assert(!shown(APP_SANDBOX));
    command("app stop");assert(!sandbox.active&&!sandbox_ready()&&!timers.head);
    command("app example");sandbox_dispatch();key_event(HID_ESC,0);
    assert(!sandbox.active&&!sandbox_ready()&&!timers.head&&!sandbox.state.r[0]&&!desk.windows[APP_SANDBOX].visible);
}
int main(void){
    hz=1000000;
    screen=(Display){NULL,1920,1080,1920,0};
    uint32_t *arena=calloc(1,canvas_bytes());assert(arena);
    canvas_init(arena);desktop_start();check_parser();check_app();
    free(arena);
    printf("PASS bounded NAPP text, workspace load and replacement, private state, timer wrap, paused paint, input queue and stop (%zu bytes)\n",sizeof sandbox+sizeof sandbox_view);
}
