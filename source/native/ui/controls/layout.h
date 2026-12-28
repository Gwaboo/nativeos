// Logical bounds are shared by painting and pointer dispatch. Negative
// horizontal offsets anchor a button to the right edge of its container.
enum { BUTTON_H=27, SIDE_W=158, SIDE_H=32, SIDE_GUTTER=9, SIDE_TOP=10 };
typedef struct {short x,y,w;} Button;
static Bounds button_rect(Bounds box,Button spec){
    return (Bounds){box.x+spec.x+(spec.x<0?box.w:0),box.y+spec.y,spec.w,BUTTON_H};
}
static int contains(Bounds b,int x,int y){return hit(x,y,b.x,b.y,b.w,b.h);}
static int button_at(Bounds b,const Button *list,int count,int x,int y){
    for(int i=0;i<count;i++)if(contains(button_rect(b,list[i]),x,y))return i;
    return -1;
}
static Bounds side_rect(Bounds b,int i,int step){
    return (Bounds){b.x+SIDE_GUTTER,b.y+CONTENT_Y+SIDE_TOP+i*step,SIDE_W,SIDE_H};
}
static int side_at(Bounds b,int x,int y,int step,int count){
    int i=(y-b.y-CONTENT_Y-SIDE_TOP)/step;
    return i>=0&&i<count&&contains(side_rect(b,i,step),x,y)?i:-1;
}
enum { NAV_BACK,NAV_NEXT,NAV_UP,NAV_ACTION,NAV_BUTTONS,NAV_PATH };
static const Button nav_buttons[NAV_BUTTONS]={
    {8,TITLE_H+6,32},{44,TITLE_H+6,32},{80,TITLE_H+6,32},{-101,TITLE_H+6,91}
};
static Bounds nav_field(Bounds b){
    return (Bounds){b.x+120,b.y+TITLE_H+6,b.w-230,BUTTON_H};
}
static int nav_at(Bounds b,int x,int y){
    if(contains(nav_field(b),x,y))return NAV_PATH;
    return button_at(b,nav_buttons,NAV_BUTTONS,x,y);
}
