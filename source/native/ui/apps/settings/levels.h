// Shared slider geometry for sound levels and the four pointer speeds.
static Bounds level_bar(Bounds b,int row){
    return (Bounds){b.x+8,b.y+40+row*110,b.w-96,24};
}
static int level_hit(Bounds t,int x,int y){
    return hit(x,y,t.x-7,t.y,t.w+15,t.h);
}
static int level_at(Bounds t,int x,int limit){
    return (clamp_value(x-t.x,0,t.w)*limit+t.w/2)/t.w;
}
static void paint_level(Bounds t,int value,int limit,unsigned ink){
    int pos=t.w*value/limit;
    box(t.x,t.y+10,t.w,4,DESK_EDGE);
    if(pos)box(t.x,t.y+10,pos,4,ink);
    dot(t.x+pos,t.y+12,7,ink);
}
static void pointer_step(int step){
    step=clamp_value(step,0,3);
    if(step==panel.pointer_step)return;
    panel.pointer_step=step;
#ifdef NATIVE_OUTPUT
    save_desktop();
#endif
}
static void draw_pointer_speed(Bounds b){
    Bounds t=level_bar(b,0);
    label(b.x,b.y+19,b.x+b.w,17,FG,"Pointer speed");
    paint_level(t,panel.pointer_step,3,BLUE);
    for(int i=0;i<4;i++){
        int x=t.x+t.w*i/3;
        char text[]={'x',(char)('1'+i),0};
        if(i!=panel.pointer_step)dot(x,t.y+12,3,DESK_DIM);
        label(x-8,t.y+43,x+24,17,i==panel.pointer_step?BLUE:DESK_DIM,text);
    }
}
