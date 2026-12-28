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
static Panel previous;
static int panel_valid;
#include "drivers/display/raster.h"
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
static void note(const char *s){
    begin_frame();
    box(80,839,1440,59,BG);
    label(80,878,1520,27,WARM,s);
    present_frame(0);
}
// 60 intervals at ~200 ms per sample. Only redraw the changed graphs.
static void plot_core(const Panel *p,unsigned k,int all){
    int x=80+372*k;
    static const unsigned ink[]={BLUE,GREEN,0xb49aff,WARM};
    static const char *names[]={"Idle","Xorshift","FIR filter","Benchmark","Offline"};
    unsigned mode=p->job[k],col=ink[k];
    if(mode>4)mode=4;
    int dirty=all||previous.points!=p->points||previous.job[k]!=p->job[k];
    for(int i=0;!dirty&&i<HISTORY;i++)dirty=previous.trace[k][i]!=p->trace[k][i];
    if(!dirty)return;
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
    int old=0;
    for(int i=(int)first*320/60;i<=320;i++){
        unsigned a=(unsigned)i*60/320,t=(unsigned)i*60%320;
        unsigned b=a<60?a+1:a;
        unsigned h=p->trace[k][a]*(320-t)+p->trace[k][b]*t;
        int y=floor-(int)((h*88+16000)/32000);
        if(y<floor)box(x+i,y+1,1,floor-y,shade);
        if(!old)old=y;
        int lo=old<y?old:y,hi=old>y?old:y;
        box(x+i,lo-1,1,hi-lo+3,col);
        old=y;
    }
    box(x+318,old-3,6,7,col);
}
// The saved canvas stays cursor-free. Composite a small arrow for the
// present pass, then restore only its backing pixels in RAM.
static void panel_present(const Panel *p,int all){
    enum {W=15,H=21};
    uint32_t saved[H][W];
    for(int pass=0;pass<2;pass++){
        const Panel *m=pass?p:&previous;
        if(!m->pointer)continue;
        for(unsigned j=0;j<H&&m->my+j<screen.height;j++){
            unsigned end=m->mx+W;
            if(end>screen.width)end=screen.width;
            uint32_t *row=paint_row(m->my+j,m->mx,end)+m->mx;
            if(!pass)continue;
            for(unsigned i=0;i<end-m->mx;i++){
                saved[j][i]=row[i];
                unsigned edge=j*3/4;
                int head=j<16&&i<=edge;
                int stem=j>=12&&i>=j/2-2&&i<=j/2+2;
                if(head||stem){
                    int rim=head?(!i||i==edge||j==15):(i==j/2-2||i==j/2+2||j==20);
                    row[i]=color(rim?0x020911:m->buttons?GREEN:FG);
                }
            }
        }
    }
    present_frame(all);
    if(p->pointer)for(unsigned j=0;j<H&&p->my+j<screen.height;j++)
        for(unsigned i=0;i<W&&p->mx+i<screen.width;i++)
            canvas[(uint64_t)(p->my+j)*screen.width+p->mx+i]=saved[j][i];
}
#include "resources.h"
static void panel_draw(const Panel *p){
    char val[80],*q;
    int all=!panel_valid;
    begin_frame();
    if(all){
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
    int phase_changed=p->phase!=previous.phase;
    int online=p->phase==NET_ONLINE;
    if(all||phase_changed||p->ssh!=previous.ssh||p->identify!=previous.identify){
        static const char *const state[]={"Starting","No link","DHCP","DHCP","Retrying","Online","Offline"};
        box(970,16,550,85,BG);
        if(p->identify)label(980,70,1260,25,BLUE,"Identified");
        box(1290,50,18,18,online?GREEN:WARM);
        label(1325,69,1520,28,online?GREEN:WARM,
              online&&p->ssh==2?"Connected":state[p->phase]);
        box(1150,167,375,82,BG);
        label(1160,227,1520,44,FG,!online?"--":p->ssh<0?"Unavailable":p->ssh?"Port 2222":"Starting");
    }
    if(all||phase_changed||p->ip!=previous.ip||p->mbps!=previous.mbps){
        static const char *const progress[]={"Starting","Waiting for link","Seeking offer","Requesting IP",
                                            "Retrying DHCP","","No adapter"};
        box(72,167,1050,82,BG);
        q=val;
        for(int i=3;i>=0;i--){q=number(q,(p->ip>>(i*8))&255);if(i)*q++='.';}
        label(80,231,748,online?61:48,BLUE,online?val:progress[p->phase]);
        append_text(number(val,p->mbps)," Mbps");
        label(780,227,1120,44,FG,p->mbps==1000?"1 Gbps":p->mbps?val:"--");
    }
    if(all||p->mhz!=previous.mhz){
        box(770,325,360,73,BG);
        append_text(decimal(val,(p->mhz+5)/10)," GHz");
        label(780,376,1120,43,FG,p->mhz?val:"--");
    }
    if(all||p->temperature!=previous.temperature){
        box(1150,325,375,73,BG);
        append_text(number(val,p->temperature)," \260C");
        label(1160,376,1520,43,p->temperature>=85?WARM:FG,p->temperature?val:"--");
    }
    draw_ram(p,all);
    draw_volumes(p,all);
    for(unsigned i=0;i<4;i++)plot_core(p,i,all);
    panel_present(p,all);
    previous=*p;panel_valid=1;
}
#endif
