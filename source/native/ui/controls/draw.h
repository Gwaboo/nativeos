static void rect(int x,int y,int w,int h,int r,unsigned c){
    for(int j=0;j<r;j++){
        int d=r-j-1,i=0;
        while((r-i)*(r-i)+d*d>r*r)i++;
        box(x+i,y+j,w-2*i,1,c);box(x+i,y+h-1-j,w-2*i,1,c);
    }
    box(x,y+r,w,h-2*r,c);
}
static void dot(int x,int y,int r,unsigned c){rect(x-r,y-r,2*r,2*r,r,c);}
static void str(int x,int y,int sz,int fg,const char*s){
    label(x,y,1599,sz,fg,s);
}
static void stroke(int x,int y,int a,int b,int w,unsigned c){
    int n=(a>x?a-x:x-a)+(b>y?b-y:y-b);
    if(!n){box(x,y,w,w,c);return;}
    for(int i=0;i<=n;i++)box(x+i*(a-x)/n-w/2,y+i*(b-y)/n-w/2,w,w,c);
}
static void button(int x,int y,int w,const char *s,int active){
    box(x,y,w,BUTTON_H,active?DESK_SEL:DESK_BAR);
    label(x+10,y+19,x+w-6,16,active?DESK_ACCENT:FG,s);
}
static void side_button(int x,int y,const char *s,int active){
    if(active){box(x,y,SIDE_W,SIDE_H,DESK_SEL);box(x,y+6,3,20,DESK_ACCENT);}
    label(x+14,y+22,x+155,17,active?FG:DESK_DIM,s);
}
static void statusbar(Bounds b,const char *message){
    begin_layer();
    label(b.x+16,b.y+b.h-10,b.x+b.w-26,15,DESK_DIM,message);
}
static void scrollbar(int x,int y,int h,int start,int count,int rows){
    if(count<=rows)return;
    box(x,y,6,h,DESK_EDGE);
    start=clamp_value(start,0,count-rows);
    int length=h*rows/count;
    box(x,y+(h-length)*start/(count-rows),6,length,DESK_DIM);
}

static void paint_button(Bounds b,Button spec,const char *s,int active){
    Bounds r=button_rect(b,spec);
    button(r.x,r.y,r.w,s,active);
}
static void nav(Bounds b,const char *path,const char *action){
    begin_layer();
    box(b.x,b.y+TITLE_H,b.w,NAV_H,0x141829);
    paint_button(b,nav_buttons[NAV_BACK],"<",0);
    paint_button(b,nav_buttons[NAV_NEXT],">",0);
    paint_button(b,nav_buttons[NAV_UP],"^",0);
    Bounds field=nav_field(b);
    box(field.x,field.y,field.w,field.h,0x222945);
    label(field.x+10,field.y+19,field.x+field.w-10,16,FG,path);
    paint_button(b,nav_buttons[NAV_ACTION],action,0);
    box(b.x,b.y+CONTENT_Y,SIDE,b.h-CONTENT_Y-30,0x151c30);
    box(b.x+SIDE-1,b.y+CONTENT_Y,1,b.h-CONTENT_Y-30,DESK_EDGE);
}
