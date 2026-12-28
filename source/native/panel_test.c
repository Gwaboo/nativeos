// Host render of the same pixels Native writes. Run with --preview for PPM.
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>
static volatile uint32_t *fb;
static unsigned sw,sh,stride;
#include "panel.h"
static void render(unsigned w,unsigned h,int output){
    sw=w;sh=h;stride=w+7;
    uint32_t *buf=calloc(stride*h,4);assert(buf);
    fb=buf;panel_valid=0;
    Panel p={.online=1,.ssh=1,.ip=0xc0a801df,.mbps=1000,.mhz=3052,.temperature=39,
        .total={21462253568ULL,268417024},.available={21462122496ULL,187343872}};
    panel_draw(&p);
    if(output){
        printf("P6\n%u %u\n255\n",w,h);
        for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
            uint32_t rgb=buf[y*stride+x];
            putchar(rgb>>16);putchar(rgb>>8);putchar(rgb);
        }
    }
    p.temperature=100;p.ssh=2;p.identify=1;p.mhz=799;p.ip=0xffffffff;
    p.available[1]=p.total[1]=0;
    panel_draw(&p);
    uint32_t *snapshot=malloc(stride*h*4);assert(snapshot);
    memcpy(snapshot,buf,stride*h*4);
    panel_valid=0;panel_draw(&p);
    assert(!memcmp(snapshot,buf,stride*h*4));
    for(unsigned y=0;y<h;y++)for(unsigned x=w;x<stride;x++)assert(!buf[y*stride+x]);
    note("Restarting");
    free(snapshot);free(buf);
}
int main(int argc,char **argv){
    if(argc==2&&!strcmp(argv[1],"--preview")){render(1920,1080,1);return 0;}
    render(640,360,0);render(1024,768,0);render(1920,1080,0);
    red_first=1;render(1366,768,0);render(3840,2160,0);
    puts("PASS: status view stride, bounds, partial redraw and full redraw");
}
