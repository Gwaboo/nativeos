// GpuHead routing stays below the scene recorder. A single monitor still
// takes the original contiguous span path, without a per-pixel lookup.
#include "../../../display/span.h"
typedef struct { Display fb; unsigned x,y; } GpuHead;
static struct {
    GpuHead heads[8];
    unsigned count,primary,wall_w,wall_h;
} outputs;
static unsigned raster_origin;

static inline int output_contains(const GpuHead *o,unsigned x,unsigned y){
    return x-o->x<o->fb.width&&y-o->y<o->fb.height;
}
// Limit motion in the unused corners of a staggered monitor layout.
static void output_pointer(int *x,int *y){
    if(outputs.count<2)return;
    unsigned best=~0u;
    int xx=*x,yy=*y;
    for(unsigned i=0;i<outputs.count;i++){
        const GpuHead *o=outputs.heads+i;
        if(output_contains(o,*x,*y))return;
        int a=o->x,b=o->y,r=a+o->fb.width-1,s=b+o->fb.height-1;
        int px=*x<a?a:*x>r?r:*x,py=*y<b?b:*y>s?s:*y;
        int dx=*x-px,dy=*y-py;
        unsigned d=dx*dx+dy*dy;
        if(d<best){best=d;xx=px;yy=py;}
    }
    *x=xx;*y=yy;
}
static void output_span(unsigned x,unsigned y,const uint32_t *src,const uint32_t *old,unsigned n){
    for(unsigned i=0;i<outputs.count;i++){
        const GpuHead *o=outputs.heads+i;
        if(y-o->y>=o->fb.height)continue;
        unsigned l=x>o->x?x:o->x,r=o->x+o->fb.width;
        if(r>x+n)r=x+n;
        if(l>=r)continue;
        display_write(&o->fb,l-o->x,y-o->y,src+(l-x),old?old+(l-x):NULL,r-l);
    }
}
// Tile the immutable wallpaper from the boot mode. Never read pixels
// back from WC device memory or allocate a virtual-desktop-sized bitmap.
static void output_background(const uint32_t *base,unsigned x,unsigned y,unsigned n,uint32_t *row){
    unsigned w=outputs.wall_w;
    const uint32_t *p=base+(uint64_t)(y%outputs.wall_h)*w;
    x%=w;
    for(unsigned k=0;k<n;k++){
        row[k]=p[x++];
        if(x==w)x=0;
    }
}
#define NATIVE_OUTPUT 1
