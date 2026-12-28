// Native design grid, shapes and antialiased type.
#ifndef LAB_RASTER_H
#define LAB_RASTER_H
#include "../../../display/canvas.h"
#include "glyphs.h"
static int dx(int x){return (int)((uint64_t)x*screen.width/1600);}
static int dy(int y){return (int)((uint64_t)y*screen.height/900);}
static int px(int n){int w=dx(n),h=dy(n);return w<h?w:h;}
static uint32_t color(uint32_t rgb){
    return screen.red_first?((rgb>>16)|((rgb&255)<<16)|(rgb&0xff00)):rgb;
}
static void box(int x,int y,int w,int h,uint32_t c){
    int x0=dx(x),x1=dx(x+w),y1=dy(y+h);
    c=color(c);
    for(int j=dy(y);j<y1;j++){
        uint32_t *p=paint_row(j,x0,x1);
        for(int i=x0;i<x1;i++)p[i]=c;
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
            if((unsigned)(yy+j)>=screen.height)continue;
            uint32_t *row=paint_row(yy+j,xx,xx+w);
            int v=(2*j+1)*8192/em-128,b=v>>8,t=v&255;
            for(int i=0;i<w;i++){
                int u=(2*i+1)*8192/em-128,a=u>>8,s=u&255;
                unsigned top=alpha(g,a,b)*(256-s)+alpha(g,a+1,b)*s;
                unsigned bot=alpha(g,a,b+1)*(256-s)+alpha(g,a+1,b+1)*s;
                unsigned m=(top*(256-t)+bot*t)>>16;
                if(m)row[xx+i]=color(blend(c,m));
            }
        }
        pen+=g->advance*em;
    }
}
#endif
