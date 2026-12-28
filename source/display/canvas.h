// Dynamic content is finished in RAM before it reaches the screen. Track
// the touched span of each row. No reads from the physical framebuffer.
#ifndef LAB_CANVAS_H
#define LAB_CANVAS_H
#include "frame.h"
static uint32_t *canvas,*shown,*left_edge,*right_edge;
static uint64_t canvas_bytes(void){return ((uint64_t)screen.width+1)*screen.height*8;}
static void canvas_init(uint32_t *mem){
    uint64_t pixels=(uint64_t)screen.width*screen.height;
    canvas=mem;shown=canvas+pixels;left_edge=shown+pixels;right_edge=left_edge+screen.height;
}
static void begin_frame(void){
    for(unsigned y=0;y<screen.height;y++){left_edge[y]=screen.width;right_edge[y]=0;}
}
static uint32_t *paint_row(unsigned y,unsigned x0,unsigned x1){
    if(left_edge[y]>x0)left_edge[y]=x0;
    if(right_edge[y]<x1)right_edge[y]=x1;
    return canvas+(uint64_t)y*screen.width;
}
#ifdef PANEL_TEST
static uint64_t writes;
#define COUNT_PIXELS(n) (writes+=(n))
#else
#define COUNT_PIXELS(n) ((void)0)
#endif
static void present_frame(int all){
    for(unsigned y=0;y<screen.height;y++){
        unsigned x=left_edge[y],end=right_edge[y];
        if(x>=end)continue;
        uint64_t row=(uint64_t)y*screen.width;
        uint32_t *dst=screen_at(0,y),*src=canvas+row,*old=shown+row;
        while(x<end){
            // Fully changed 64-byte blocks use the same aligned streaming
            // stores as the menu. Mixed blocks only write changed pixels.
            if(end-x>=16&&!((uintptr_t)(dst+x)&63)){
                const __m128i *s=(const __m128i *)(src+x);
                __m128i a=_mm_loadu_si128(s),b=_mm_loadu_si128(s+1);
                __m128i c=_mm_loadu_si128(s+2),d=_mm_loadu_si128(s+3);
                __m128i *o=(__m128i *)(old+x);
                unsigned same=0;
                if(!all){
                    __m128i m0=_mm_cmpeq_epi32(a,_mm_loadu_si128(o));
                    __m128i m1=_mm_cmpeq_epi32(b,_mm_loadu_si128(o+1));
                    __m128i m2=_mm_cmpeq_epi32(c,_mm_loadu_si128(o+2));
                    __m128i m3=_mm_cmpeq_epi32(d,_mm_loadu_si128(o+3));
                    same=_mm_movemask_epi8(_mm_packs_epi16(_mm_packs_epi32(m0,m1),_mm_packs_epi32(m2,m3)));
                }
                if(!same){
                    screen_tile(dst+x,a,b,c,d);
                    _mm_storeu_si128(o,a);_mm_storeu_si128(o+1,b);
                    _mm_storeu_si128(o+2,c);_mm_storeu_si128(o+3,d);
                    COUNT_PIXELS(16);
                }else if(same!=65535){
                    for(unsigned diff=(~same)&65535;diff;diff&=diff-1){
                        unsigned j=x+__builtin_ctz(diff);
                        ((volatile uint32_t *)dst)[j]=old[j]=src[j];
                        COUNT_PIXELS(1);
                    }
                }
                x+=16;
            }else{
                if(all||old[x]!=src[x]){
                    ((volatile uint32_t *)dst)[x]=old[x]=src[x];
                    COUNT_PIXELS(1);
                }
                x++;
            }
        }
    }
    screen_finish();
}
#endif
