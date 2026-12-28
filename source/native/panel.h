// Framebuffer status view. Coordinates use a 1600 x 900 design grid.
#ifndef LAB_PANEL_H
#define LAB_PANEL_H
#include <stdint.h>
enum { BG=0x09111c, FG=0xeff5fc, MUTED=0x9aaec5, BLUE=0x60c2ff,
       GREEN=0x56deb3, RULE=0x243548, WARM=0xffbd70 };
#define HISTORY 61
typedef struct {
    uint8_t trace[4][HISTORY],job[4],points;
    uint32_t ip,mbps,mhz,temperature;
    uint64_t total[2],available[2];
    int online,ssh,identify;
    int pointer,mx,my,buttons;
} Panel;
static Panel previous;
static int panel_valid;
#include "raster.h"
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
    label(430,71,900,25,MUTED,"Native 17.2");
    box(80,103,1440,2,RULE);
}
static void startup_screen(void){
    panel_valid=0;
    begin_frame();header();present_frame(1);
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
        label(80,679,420,23,MUTED,"NVMe STORAGE");
        label(480,679,920,23,MUTED,"USED");
        label(1010,679,1250,23,MUTED,"FREE");
        label(1300,679,1520,23,MUTED,"TOTAL");
    }
    if(all||p->online!=previous.online||p->ssh!=previous.ssh||p->identify!=previous.identify){
        box(970,16,550,85,BG);
        if(p->identify)label(980,70,1260,25,BLUE,"Identified by X570");
        box(1290,50,18,18,p->online?GREEN:WARM);
        label(1325,69,1520,28,p->online?GREEN:WARM,
            !p->online?"Connecting":p->ssh==2?"Connected":"Online");
        box(1150,167,375,82,BG);
        label(1160,227,1520,44,FG,p->ssh?"Port 2222":p->online?"Unavailable":"--");
    }
    if(all||p->ip!=previous.ip||p->mbps!=previous.mbps){
        box(72,167,1050,82,BG);
        q=val;
        for(int i=3;i>=0;i--){q=number(q,(p->ip>>(i*8))&255);if(i)*q++='.';}
        label(80,231,748,61,BLUE,p->ip?val:"Waiting for IP");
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
    for(unsigned i=0;i<2;i++){
        if(!all&&previous.total[i]==p->total[i]&&previous.available[i]==p->available[i])continue;
        int y=744+65*i;
        uint64_t total=p->total[i],avail=p->available[i];
        box(70,y-44,1460,59,BG);
        label(80,y,451,32,FG,i?"EFI":"Workspace");
        if(!total||avail>total){label(480,y,930,30,WARM,"Unavailable");continue;}
        unsigned used=(unsigned)((total-avail)*420/total);
        box(480,y-18,420,10,RULE);
        box(480,y-18,used,10,used>=399?WARM:BLUE);
        capacity(val,avail,i);label(1010,y,1250,31,FG,val);
        capacity(val,total,i);label(1300,y,1520,31,MUTED,val);
    }
    for(unsigned i=0;i<4;i++)plot_core(p,i,all);
    panel_present(p,all);
    previous=*p;panel_valid=1;
}
#endif
