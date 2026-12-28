// Source motion has 96 intro frames, 180 selection frames and 24 fade
// frames. Re-time only the selection. Play every source delta in order.
typedef struct {int w,h;const unsigned char *p;} Font;
#include "assets.h"
enum { INTRO=96, ORIGINAL=180, FADE=24, SECONDS=2, SELECT=60*SECONDS,
       AUTO_FRAMES=INTRO+SELECT+FADE, MANUAL=INTRO+ORIGINAL+FADE };
static unsigned source_end(unsigned frame_index){
    if(frame_index<INTRO)return frame_index+1;
    if(frame_index>=INTRO+SELECT)return frame_index+1+ORIGINAL-SELECT;
    return INTRO+((frame_index+1-INTRO)*ORIGINAL)/SELECT;
}
// The original timer is part of the baked artwork. Replace its entire
// 64-byte-aligned strip with the original font at the new time base.
static inline int timer_tile(unsigned slot){
    return slot>=496*80&&slot<508*80&&slot%80>=4&&slot%80<28;
}
static float ease(float t){
    if(t<=0)return 0;
    if(t>=1)return 1;
    return t*t*(3-2*t);
}
static UINT32 tint(UINT32 bg,UINT32 fg,unsigned a){
    unsigned k=256-a;
    return ((((fg&0xff00ff)*a+(bg&0xff00ff)*k)>>8)&0xff00ff)|
           ((((fg&0xff00)*a+(bg&0xff00)*k)>>8)&0xff00);
}
static void draw_countdown(unsigned i){
    if(i<61)return;
    float alpha=ease((i/60.f-1.02f)/.52f);
    unsigned a=(unsigned)(256*alpha*(1-ease(((float)i-INTRO-SELECT)/FADE)));
    int x=97-64+(int)(-28*(1-alpha));
    unsigned elapsed=i<=INTRO?0:i-INTRO;
    int width=elapsed>=SELECT?0:204*(SELECT-elapsed)/SELECT;
    Font digits=elapsed<60?Sec2:Sec1;
    for(int y=0;y<12;y++){
        UINT32 row[384] __attribute__((aligned(16)));
        for(int j=0;j<384;j++)row[j]=palette[0];
        if(y>=1&&y<=10)for(int j=0;j<Booting.w;j++)
            row[x+3+j]=tint(palette[0],0x65fce7,a*Booting.p[(y-1)*Booting.w+j]>>8);
        if(y==5||y==6)for(int j=0;j<204;j++)
            row[x+96+j]=tint(palette[0],j<width?0x65fce7:0x293746,a);
        for(int j=0;j<digits.w;j++)
            row[x+320+j]=tint(palette[0],0x65fce7,a*digits.p[y*digits.w+j]>>8);
        for(int j=0;j<24;j++){
            __m128i *v=(__m128i *)(row+16*j);
            screen_tile(dest[(496+y)*80+4+j],v[0],v[1],v[2],v[3]);
        }
    }
    screen_finish();
}
