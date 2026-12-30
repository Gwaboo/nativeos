// Shared telemetry snapshot and display primitives.
#ifndef LAB_PANEL_H
#define LAB_PANEL_H
#include <stdint.h>
#include "version.h"
#include "core/cpu/topology.h"
enum { BG=0x09111c, FG=0xeff5fc, BLUE=0x60c2ff,
       GREEN=0x56deb3, WARM=0xffbd70 };
// Bound the combined eight-window scene, including Store and two active
// timers. Boot and recovery retain their smaller canvas.
#define DISPLAY_OP_LIMIT 12288
#include "../../display/raster.h"
enum { HISTORY=PLOT_POINTS, MONITOR_CORES=4, MONITOR_ROWS=MONITOR_CORES+1 };
_Static_assert(MONITOR_ROWS<=(unsigned)PLOTS,"one plot per core plus RAM");
#include "network/phase.h"
typedef struct {
    uint8_t trace[CPU_LIMIT][HISTORY],job[CPU_LIMIT],points;
    uint32_t ip,mbps,mhz,temperature,freq_limit;
    uint64_t total[4],available[4];
    uint8_t drive[4],state[4];
    uint64_t ram[HISTORY],ram_free;
    NetPhase phase;
    int ssh,identify;
    int pointer,mx,my,buttons,pointer_step;
} Panel;
static int panel_valid;
static unsigned paint_charts;
static char *number(char *p,uint64_t n){
    if(n>=10)p=number(p,n/10);
    *p++='0'+n%10;*p=0;return p;
}
static char *signed_number(char *p,int value){
    if(value<0)*p++='-';
    return number(p,value<0?0u-(unsigned)value:(unsigned)value);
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
static inline void note(const char *s){
    begin_frame();
    if(surface->valid){
        *recording=*canvas_visible();
        begin_layer();
    }
    box(80,839,1440,59,BG);
    label(80,878,1520,27,WARM,s);
    panel_valid=present_frame(0,raster_span);
}
static void draw_pointer(const Panel *p){
    begin_layer();
    if(p->pointer)emit_op(p->mx,p->my,15,21,POINTER,0,display_color(p->buttons?GREEN:FG));
}
#endif
