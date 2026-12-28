// Framebuffer status view. Coordinates use a 1600 x 900 design grid.
#ifndef LAB_PANEL_H
#define LAB_PANEL_H
#include <stdint.h>
#include "glyphs.h"
enum { BG=0x09111c, FG=0xeff5fc, MUTED=0x9aaec5, BLUE=0x60c2ff,
       GREEN=0x56deb3, RULE=0x243548, WARM=0xffbd70 };
typedef struct {
    uint32_t ip,mbps,mhz,temperature;
    uint64_t total[2],available[2];
    int online,ssh,identify;
} Panel;
static Panel previous;
static int panel_valid,red_first;
static int dx(int x){return (int)((uint64_t)x*sw/1600);}
static int dy(int y){return (int)((uint64_t)y*sh/900);}
static int px(int n){int w=dx(n),h=dy(n);return w<h?w:h;}
static uint32_t color(uint32_t rgb){
    return red_first?((rgb>>16)|((rgb&255)<<16)|(rgb&0xff00)):rgb;
}
static void box(int x,int y,int w,int h,uint32_t c){
    int x1=dx(x+w),y1=dy(y+h);
    c=color(c);
    for(int j=dy(y);j<y1;j++){
        volatile uint32_t *p=fb+j*stride;
        for(int i=dx(x);i<x1;i++)p[i]=c;
    }
}
static uint32_t blend(uint32_t fg,unsigned a){
    unsigned k=256-a;
    return (((fg&0xff00ff)*a+(BG&0xff00ff)*k)&0xff00ff00)>>8 |
           (((fg&0x00ff00)*a+(BG&0x00ff00)*k)&0x00ff0000)>>8;
}
static unsigned alpha(const Glyph *g,int x,int y){
    return (unsigned)x<(unsigned)g->w && (unsigned)y<(unsigned)g->h?
        coverage[g->at+y*g->w+x]:0;
}
static void label(int x,int y,int end,int size,uint32_t c,const char *text){
    int base=dy(y),em=px(size),limit=dx(end);
    int pen=dx(x)*64;
    for(;*text;text++){
        unsigned ch=(unsigned char)*text;
        const Glyph *g=&glyphs[ch==176?95:ch>=32&&ch<=126?ch-32:31];
        int xx=(pen+g->left*em+32)/64,yy=base+(g->top*em-32)/64;
        int w=(g->w*em+63)/64,h=(g->h*em+63)/64;
        if(xx+w>limit)break;
        // Sample glyph coverage in fixed point. No framebuffer reads.
        for(int j=0;j<h;j++){
            if((unsigned)(yy+j)>=sh)continue;
            int v=(2*j+1)*8192/em-128,b=v>>8,t=v&255;
            for(int i=0;i<w;i++){
                int u=(2*i+1)*8192/em-128,a=u>>8,s=u&255;
                unsigned top=alpha(g,a,b)*(256-s)+alpha(g,a+1,b)*s;
                unsigned bot=alpha(g,a,b+1)*(256-s)+alpha(g,a+1,b+1)*s;
                unsigned m=(top*(256-t)+bot*t)>>16;
                if(m)fb[(yy+j)*stride+xx+i]=color(blend(c,m));
            }
        }
        pen+=g->advance*em;
    }
}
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
    label(430,71,900,25,MUTED,"Native 14.4");
    box(80,116,1440,2,RULE);
}
static void note(const char *s){
    box(80,805,1440,80,BG);
    label(80,853,1520,27,WARM,s);
}
static void panel_draw(const Panel *p){
    char val[80],*q;
    int all=!panel_valid;
    if(all){
        header();
        label(80,192,730,23,MUTED,"IP ADDRESS");
        label(780,192,1100,23,MUTED,"ETHERNET");
        label(1160,192,1520,23,MUTED,"SSH / SFTP");
        box(80,331,1440,2,RULE);
        label(80,409,730,23,MUTED,"PROCESSOR");
        label(80,488,730,45,FG,"Intel Core i5-6500T");
        label(780,409,1100,23,MUTED,"FREQUENCY");
        label(1160,409,1520,23,MUTED,"CORE TEMP");
        box(80,551,1440,2,RULE);
        label(80,631,420,23,MUTED,"NVMe STORAGE");
        label(480,631,920,23,MUTED,"USED");
        label(1010,631,1250,23,MUTED,"FREE");
        label(1300,631,1520,23,MUTED,"TOTAL");
    }
    if(all||p->online!=previous.online||p->ssh!=previous.ssh||p->identify!=previous.identify){
        box(970,16,550,85,BG);
        if(p->identify)label(980,70,1260,25,BLUE,"Identified by X570");
        box(1290,50,18,18,p->online?GREEN:WARM);
        label(1325,69,1520,28,p->online?GREEN:WARM,
            !p->online?"Connecting":p->ssh==2?"Connected":"Online");
        box(1150,215,375,100,BG);
        label(1160,272,1520,44,FG,p->ssh?"Port 2222":p->online?"Unavailable":"--");
    }
    if(all||p->ip!=previous.ip||p->mbps!=previous.mbps){
        box(72,215,1050,103,BG);
        q=val;
        for(int i=3;i>=0;i--){q=number(q,(p->ip>>(i*8))&255);if(i)*q++='.';}
        label(80,277,748,68,BLUE,p->ip?val:"Waiting for IP");
        append_text(number(val,p->mbps)," Mbps");
        label(780,272,1120,44,FG,p->mbps==1000?"1 Gbps":p->mbps?val:"--");
    }
    if(all||p->mhz!=previous.mhz){
        box(770,423,360,100,BG);
        append_text(decimal(val,(p->mhz+5)/10)," GHz");
        label(780,488,1120,49,FG,p->mhz?val:"--");
    }
    if(all||p->temperature!=previous.temperature){
        box(1150,423,375,100,BG);
        append_text(number(val,p->temperature)," \260C");
        label(1160,488,1520,49,p->temperature>=85?WARM:FG,p->temperature?val:"--");
    }
    for(unsigned i=0;i<2;i++){
        if(!all&&previous.total[i]==p->total[i]&&previous.available[i]==p->available[i])continue;
        int y=710+80*i;
        uint64_t total=p->total[i],avail=p->available[i];
        box(70,y-49,1460,70,BG);
        label(80,y,451,32,FG,i?"EFI":"Workspace");
        if(!total||avail>total){label(480,y,930,30,WARM,"Unavailable");continue;}
        unsigned used=(unsigned)((total-avail)*420/total);
        box(480,y-18,420,10,RULE);
        box(480,y-18,used,10,used>=399?WARM:BLUE);
        capacity(val,avail,i);label(1010,y,1250,31,FG,val);
        capacity(val,total,i);label(1300,y,1520,31,MUTED,val);
    }
    previous=*p;panel_valid=1;
}
#endif
