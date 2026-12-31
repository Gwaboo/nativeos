#include "raster.h"
// All portable boot and setup views share the same logical coordinates.
enum { SETUP_LEFT=148,SETUP_WIDTH=1304,SETUP_TEXT=177,SETUP_END=1442,
       SETUP_FIRST=196,SETUP_STEP=42,SETUP_EM=24 };
static void setup_header(const char *title,unsigned reveal){
    begin_frame();
    emit_op(0,0,screen.width,screen.height,FILL,0,display_color(0x0b1526));
    // Fit the menu without stretching the artwork or switching display modes.
    int w=screen.width,h=screen.height;
    if(w*9>h*16)w=h*16/9;
    else h=w*9/16;
    viewport=(Damage){((int)screen.width-w)/2,((int)screen.height-h)/2,w,h};
    begin_layer();
    int height=40-(int)((20-reveal)*(20-reveal)*36/400);
    box(SETUP_LEFT,114-height,7,height,0xff9754);
    begin_layer();
    label(179,107,420,39,0xf6f9ff,"NativeOS");
    label(435,105,1480,32,0xc7d5ea,title);
    box(SETUP_LEFT,148,SETUP_WIDTH,2,0x2b405b);
}
static void setup_highlight(int y){
    box(SETUP_LEFT,y-30,SETUP_WIDTH,37,0x162841);
    box(SETUP_LEFT,y-30,4,37,0xff9754);
}
static const char *setup_line(int y,const char *s,unsigned color){
    return label(SETUP_TEXT,y,SETUP_END,SETUP_EM,color,s);
}
static int setup_present(void){
    viewport=(Damage){0};
    return present_frame(0,raster_span);
}
