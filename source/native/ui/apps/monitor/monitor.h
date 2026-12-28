// Normalize only the populated samples, with a minimum 128 KiB range.
// Feed RAM into the same plot path as the four CPU traces.
static void memory_trace(const Panel *p,uint8_t *data){
    unsigned first=HISTORY-p->points;
    uint64_t lo=p->ram[60],hi=lo;
    for(unsigned i=first;i<HISTORY;i++){
        if(p->ram[i]<lo)lo=p->ram[i];
        if(p->ram[i]>hi)hi=p->ram[i];
    }
    uint64_t pad=hi-lo<30?(33-(hi-lo))/2:(hi-lo)/6+1;
    lo=lo>pad?lo-pad:0;hi+=pad;
    for(unsigned i=0;i<HISTORY;i++)data[i]=i<first?0:(unsigned)((p->ram[i]-lo)*100/(hi-lo));
}
static void draw_monitor(Bounds b){
    int x=b.x+30,y=b.y+APP_TOP+42,w=b.w-60;
    char v[56];
    label(x,y,x+290,25,FG,"Activity");
    append_text(decimal(v,(panel.mhz+5)/10)," GHz");
    label(x+w-260,y,x+w-130,22,BLUE,panel.mhz?v:"--");
    append_text(number(v,panel.temperature)," \260C");
    label(x+w-110,y,x+w,22,WARM,panel.temperature?v:"--");
    int step=(b.h-152-MENU_BAR_H)/5;
    uint8_t ram[HISTORY];memory_trace(&panel,ram);
    for(int k=0;k<5;k++){
        begin_layer();
        int bottom=y+step*(k+1);
        if(k==4)append_text(v,"RAM");
        else number(append_text(v,"Core "),k);
        label(x,bottom-25,x+90,18,FG,v);
        int width=360,span=w-218;
        int base=x+115;
        int height=clamp_value(step-17,22,100);
        static const unsigned series[]={0xffaf3c,0x79b5ff,0x43ddba,0xb8a0ff,0xf482ab};
        unsigned c=series[k];
        box(base,bottom-height,span,height+1,0x0a1221);
        for(int j=1;j<6;j++)box(base+span*j/6,bottom-height,1,height,0x1d2b40);
        box(base,bottom-height/2,span,1,0x1d2b40);
        if((k==4||panel.job[k]!=4)&&panel.points){
            const uint8_t *data=k==4?ram:panel.trace[k];
            uint8_t h[425];int first=(HISTORY-panel.points)*width/60;
            for(int i=first;i<=width;i++){
                int a=i*60/width,t=i*60%width,bb=a==60?a:a+1;
                h[i]=(data[a]*(width-t)+data[bb]*t)*height/(width*100);
            }
            int left=dx(base),extent=dx(base+span)-left;
            viewport=(Damage){left,0,extent*1600/width,desktop_view.h};
            plot(0,bottom,first,width,h,c,0x193045);
            viewport=desktop_view;
            if(k==4)append_text(decimal(v,(unsigned)((panel.ram[60]*100+128)/256))," MiB");
            else append_text(number(v,data[HISTORY-1]),"%");
        }else append_text(v,"Offline");
        label(base+span+13,bottom-20,x+w,k==4?16:20,c,v);
    }
    append_text(capacity(append_text(v,"Last 12 s   /   RAM auto scale   /   "),panel.ram_free*4096,0)," free");
    statusbar(b,v);
}
