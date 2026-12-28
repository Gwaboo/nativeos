// Hardware-facing surface. All scene coordinates are in visible pixels.
#ifndef LAB_FRAME_H
#define LAB_FRAME_H
#include <stdint.h>
typedef struct {
    uint32_t *pixels;
    uint32_t width,height,pitch;
    int red_first;
} Display;
static Display screen;
static inline uint32_t display_color(uint32_t rgb){
    return screen.red_first?((rgb>>16)|((rgb&255)<<16)|(rgb&0xff00)):rgb;
}
static inline uint32_t tint(uint32_t bg,uint32_t fg,unsigned a){
    unsigned k=256-a;
    return ((((fg&0xff00ff)*a+(bg&0xff00ff)*k)>>8)&0xff00ff)|
           ((((fg&0xff00)*a+(bg&0xff00)*k)>>8)&0x00ff00);
}
#endif
