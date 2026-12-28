// Inset in framebuffer pixels. At 75% scale adjacent logical x coordinates
// can land on the same pixel and the inner fill would erase a side.
static void network_icon(unsigned bg){
    int x=dx(1144),y=dy(878),w=dx(1160)-x,h=dy(888)-y;
    int border=px(1);
    if(border<1)border=1;
    unsigned ink=display_color(0xffbe88);
    emit_op(x,y,w,h,FILL,0,ink);
    emit_op(x+border,y+border,w-2*border,h-2*border,FILL,0,display_color(bg));

    int foot=dy(890),stem=2*border;
    emit_op(x+(w-stem)/2,y+h,stem,foot-y-h,FILL,0,ink);
    emit_op(x+w/4,foot,w-2*(w/4),border,FILL,0,ink);
}
static void desktop_base(void){
    int bg=0x18172d,ink=0xfff6ef;
    if(desk.solid)box(0,0,desktop_width,desktop_height,0x18233a);
    begin_layer();
    box(0,task_y,desktop_width,BAR_H,bg);
    box(0,task_y,desktop_width,2,0x473951);
    viewport.y=screen.height-viewport.h;
    rect(6,871,99,26,5,0x393150);
    for(int i=0;i<3;i++)box(18+i*5,885-4*i,3,6+4*i,0xffbe88);
    str(41,889,16,ink,"Native");
    // Small launcher glyphs drawn at the intended taskbar size.
    rect(128,876,10,6,2,0xe7882f);rect(128,878,21,14,2,0xe7882f);
    box(130,880,17,3,0xffefd4);rect(128,882,21,10,2,apps[APP_FILES].color);
    rect(172,876,21,17,3,apps[APP_CONSOLE].color);rect(173,879,19,13,2,0x102340);
    stroke(177,882,180,885,1,ink);stroke(180,885,177,888,1,ink);
    box(182,888,6,1,0x76dfff);
    rect(216,875,21,16,3,apps[APP_MONITOR].color);rect(217,876,19,14,2,0x0d3542);
    box(225,891,3,2,apps[APP_MONITOR].color);box(221,893,11,1,apps[APP_MONITOR].color);
    int p[]={218,884,222,884,224,879,227,887,230,882,232,884,234,884};
    for(int i=0;i<12;i+=2)stroke(p[i],p[i+1],p[i+2],p[i+3],1,apps[APP_MONITOR].color);
    for(int i=-1;i<=1;i++)for(int j=-1;j<=1;j++)if(i||j)
        dot(271+i*(j?6:8),884+j*(i?6:8),2,apps[APP_SETTINGS].color);
    dot(271,884,8,apps[APP_SETTINGS].color);dot(271,884,5,bg);dot(271,884,3,apps[APP_SETTINGS].color);
    for(int k=0;k<APPS;k++)if(desk.windows[k].visible)
        box(125+k*44,897,27,3,foreground()==k?DESK_ACCENT:0x706885);
    begin_layer();
    viewport.x=screen.width-viewport.w;
    char value[50];
    if(desk.locks&2)str(890,889,15,DESK_ACCENT,"CAPS");
    if(!(desk.locks&1))str(853,889,15,DESK_DIM,"NAV");
    if(desk.locks&4)str(945,889,15,DESK_ACCENT,"SCROLL");
    if(panel.identify)str(710,889,15,DESK_ACCENT,"Identified");
    if(panel.mbps)str(1034,889,15,DESK_DIM,panel.mbps==1000?"1 Gbps":"Ethernet");
    network_icon(bg);
    ui_ip(value);
    label(1171,889,1334,15,ink,value);
    dot(1342,884,4,panel.ssh>0?GREEN:WARM);
    label(1353,889,1445,15,ink,panel.ssh>0?"SSH 2222":panel.phase==NET_ONLINE?"SSH off":"Offline");
    box(1446,875,1,18,0x514259);
    append_text(number(value,panel.temperature)," \260C");
    label(1462,889,1526,15,ink,panel.temperature?value:"--");
    if(!desk.clock_off)str(1534,889,16,ink,desk.time);
    viewport=(Damage){0,0,desktop_view.w*4/3,desktop_view.h*4/3};
    for(int k=0;k<APPS;k++){
        begin_layer();
        int x=48,y=39+82*k;
        if(desk.icon==k&&foreground()<0)box(x-41,y-24,82,65,DESK_SEL);
        if(k==APP_FILES){
            rect(x-15,y-12,14,7,2,0xf1962e);
            rect(x-15,y-9,30,21,3,0xe4862a);
            rect(x-13,y-6,26,7,2,0xfff4ce);
            rect(x-15,y-3,30,15,3,apps[APP_FILES].color);
            box(x-13,y-3,26,1,0xffda8c);
        }
        if(k==APP_CONSOLE){
            rect(x-15,y-12,30,25,4,apps[APP_CONSOLE].color);rect(x-13,y-8,26,19,2,0x102340);
            stroke(x-8,y-3,x-4,y+1,2,ink);stroke(x-4,y+1,x-8,y+5,2,ink);
            box(x,y+4,8,2,0x76dfff);
        }
        if(k==APP_MONITOR){
            rect(x-15,y-13,30,23,4,apps[APP_MONITOR].color);rect(x-13,y-11,26,19,2,0x0d3542);
            box(x-1,y+10,3,3,apps[APP_MONITOR].color);box(x-7,y+12,15,2,apps[APP_MONITOR].color);
            int a[]={-11,0,-7,0,-4,-6,0,4,4,-3,6,0,10,0};
            for(int i=0;i<12;i+=2)stroke(x+a[i],y+a[i+1],x+a[i+2],y+a[i+3],2,apps[APP_MONITOR].color);
        }
        if(k==APP_SETTINGS){
            for(int i=-1;i<=1;i++)for(int j=-1;j<=1;j++)if(i||j)
                dot(x+i*(j?8:11),y+j*(i?8:11),3,apps[APP_SETTINGS].color);
            dot(x,y,11,apps[APP_SETTINGS].color);dot(x,y,7,bg);dot(x,y,4,apps[APP_SETTINGS].color);
        }
        int advance=0;
        for(const char *c=apps[k].name;*c;c++)advance+=glyphs[*c-32].advance;
        int left=x-(advance*14+64)/128;
        label(left+1,y+33,150,14,0x16112e,apps[k].name);
        label(left,y+32,150,14,0xffffff,apps[k].name);
    }
}
