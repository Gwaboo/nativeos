// Framebuffer status view. Coordinates use a 1600 x 900 design grid.
#ifndef LAB_PANEL_H
#define LAB_PANEL_H
#include <stdint.h>
#include "version.h"
enum { BG=0x09111c, FG=0xeff5fc, MUTED=0x9aaec5, BLUE=0x60c2ff,
       GREEN=0x56deb3, RULE=0x243548, WARM=0xffbd70 };
#define HISTORY 61
#include "network/phase.h"
typedef struct {
    uint8_t trace[4][HISTORY],job[4],points;
    uint32_t ip,mbps,mhz,temperature;
    uint64_t total[4],available[4];
    uint8_t drive[4],state[4];
    uint64_t ram[HISTORY],ram_free;
    NetPhase phase;
    int ssh,identify;
    int pointer,mx,my,buttons;
} Panel;
static int panel_valid;
#include "../../display/raster.h"
static char *number(char *p,unsigned n){
    if(n>=10)p=number(p,n/10);
    *p++='0'+n%10;*p=0;return p;
}
static char *append_text(char *p,const char *s){
    while(*s)*p++=*s++;
    *p=0;return p;
}
static char *decimal(char *p,unsigned hundredths){
    p=number(p,hundredths/100);
    *p++='.';*p++='0'+hundredths/10%10;*p++='0'+hundredths%10;
    *p=0;return p;
}
static char *capacity(char *p,uint64_t bytes,unsigned volume){
    if(volume){
        p=number(p,(unsigned)((bytes+524288)>>20));
        return append_text(p," MiB");
    }
    p=decimal(p,(unsigned)((bytes*100+(1ULL<<29))>>30));
    return append_text(p," GiB");
}
static void header(void){
    box(0,0,1600,900,BG);
    box(80,52,9,27,BLUE);box(95,42,9,37,BLUE);box(110,32,9,47,BLUE);
    label(143,73,465,36,FG,"OptiPlex 3050");
    label(430,71,900,25,MUTED,"Native " NATIVE_VERSION);
    box(80,103,1440,2,RULE);
}
static inline void note(const char *s){
    begin_frame();
    if(surface->valid){
        *recording=surface->frames[surface->front];
        begin_layer();
    }
    box(80,839,1440,59,BG);
    label(80,878,1520,27,WARM,s);
    panel_valid=present_frame(0,raster_span);
}
// 60 intervals at ~200 ms per sample. Only redraw the changed graphs.
static void plot_core(const Panel *p,unsigned k){
    int x=80+372*k;
    static const unsigned ink[]={BLUE,GREEN,0xb49aff,WARM};
    static const char *names[]={"Idle","Xorshift","FIR filter","Benchmark","Offline"};
    unsigned mode=p->job[k],col=ink[k];
    if(mode>4)mode=4;
    begin_layer();
    char v[24];
    box(x-3,425,332,189,BG);
    number(append_text(v,"Core "),k);
    label(x,460,x+150,29,FG,v);
    unsigned used=p->trace[k][HISTORY-1];
    append_text(number(v,used),"%");
    label(x+(used==100?245:used>=10?260:277),460,x+326,28,col,
          mode==4||!p->points?"--":v);
    label(x,493,x+256,22,MUTED,k?names[mode]:"Console");
    int floor=602;
    for(int j=0;j<3;j++)box(x,floor-j*44,324,1,RULE);
    for(int j=0;j<5;j++)box(x+j*80,floor-88,1,88,0x172535);
    if(mode==4||!p->points)return;
    unsigned first=HISTORY-p->points;
    unsigned shade=((col>>3)&0x1f1f1f)+0x08111c;
    uint8_t trace[321];
    int start=(int)first*320/60;
    for(int i=start;i<=320;i++){
        unsigned a=(unsigned)i*60/320,t=(unsigned)i*60%320;
        unsigned b=a<60?a+1:a;
        unsigned h=p->trace[k][a]*(320-t)+p->trace[k][b]*t;
        trace[i]=(uint8_t)((h*88+16000)/32000);
    }
    plot(x,floor,start,320,trace,col,shade);
    box(x+318,floor-trace[320]-3,6,7,col);
}
#include "resources.h"
static void panel_content(const Panel *p){
    char val[80],*q;
    {
        header();
        label(80,153,730,23,MUTED,"IP ADDRESS");
        label(780,153,1100,23,MUTED,"ETHERNET");
        label(1160,153,1520,23,MUTED,"SSH / SFTP");
        box(80,261,1440,2,RULE);
        label(80,312,730,23,MUTED,"PROCESSOR");
        label(80,376,730,41,FG,"Intel Core i5-6500T");
        label(780,312,1100,23,MUTED,"ACTIVE CLOCK");
        label(1160,312,1520,23,MUTED,"CORE TEMP");
        box(80,409,1440,2,RULE);
        box(80,632,1440,2,RULE);
        label(80,679,338,23,MUTED,"NATIVE RAM");
        label(377,679,525,21,MUTED,"LAST 12 S");
        box(549,665,2,194,RULE);
        label(596,679,818,23,MUTED,"STORAGE");
        label(830,679,1060,23,MUTED,"USED");
        label(1100,679,1300,23,MUTED,"FREE");
        label(1340,679,1520,23,MUTED,"TOTAL");
    }
    int online=p->phase==NET_ONLINE;
    begin_layer();
    {
        static const char *const state[]={"Starting","No link","DHCP","DHCP","Retrying","Online","Offline"};
        box(970,16,550,85,BG);
        if(p->identify)label(980,70,1260,25,BLUE,"Identified");
        box(1290,50,18,18,online?GREEN:WARM);
        label(1325,69,1520,28,online?GREEN:WARM,
              online&&p->ssh==2?"Connected":state[p->phase]);
        begin_layer();
        box(1150,167,375,82,BG);
        label(1160,227,1520,44,FG,!online?"--":p->ssh<0?"Unavailable":p->ssh?"Port 2222":"Starting");
    }
    begin_layer();
    {
        static const char *const progress[]={"Starting","Waiting for link","Seeking offer","Requesting IP",
                                            "Retrying DHCP","","No adapter"};
        box(72,167,1050,82,BG);
        q=val;
        for(int i=3;i>=0;i--){q=number(q,(p->ip>>(i*8))&255);if(i)*q++='.';}
        label(80,231,748,online?61:48,BLUE,online?val:progress[p->phase]);
        append_text(number(val,p->mbps)," Mbps");
        label(780,227,1120,44,FG,p->mbps==1000?"1 Gbps":p->mbps?val:"--");
    }
    begin_layer();
    {
        box(770,325,360,73,BG);
        append_text(decimal(val,(p->mhz+5)/10)," GHz");
        label(780,376,1120,43,FG,p->mhz?val:"--");
    }
    begin_layer();
    {
        box(1150,325,375,73,BG);
        append_text(number(val,p->temperature)," \260C");
        label(1160,376,1520,43,p->temperature>=85?WARM:FG,p->temperature?val:"--");
    }
    draw_ram(p);
    draw_volumes(p);
    for(unsigned i=0;i<4;i++)plot_core(p,i);
}
static void draw_pointer(const Panel *p){
    begin_layer();
    if(p->pointer)emit_op(p->mx,p->my,15,21,POINTER,0,display_color(p->buttons?GREEN:FG));
}
static inline void panel_draw(const Panel *p){
    begin_frame();panel_content(p);draw_pointer(p);
    panel_valid=present_frame(!panel_valid,raster_span);
}
#endif
