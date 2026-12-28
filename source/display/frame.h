// Shared output for prepared menu tiles and live Native graphics.
// This layer has no UEFI calls. All pixels use the display's byte order.
#ifndef LAB_FRAME_H
#define LAB_FRAME_H
#include <stdint.h>
#include <emmintrin.h>
typedef struct {
    uint32_t *pixels;
    uint32_t width,height,pitch;
    int red_first;
} Display;
static Display screen;
static inline uint32_t *screen_at(unsigned x,unsigned y){
    return screen.pixels+(uint64_t)y*screen.pitch+x;
}
static inline void screen_tile(uint32_t *dst,__m128i a,__m128i b,__m128i c,__m128i d){
    __m128i *ptr=(__m128i *)dst;
    _mm_stream_si128(ptr,a);_mm_stream_si128(ptr+1,b);
    _mm_stream_si128(ptr+2,c);_mm_stream_si128(ptr+3,d);
}
static inline void screen_finish(void){_mm_sfence();}
#endif
