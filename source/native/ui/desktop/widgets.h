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
    box(130,880,17,3,0xffefd4);rect(128,882,21,10,2,shades[0]);
    rect(172,876,21,17,3,shades[1]);rect(173,879,19,13,2,0x102340);
    stroke(177,882,180,885,1,ink);stroke(180,885,177,888,1,ink);
    box(182,888,6,1,0x76dfff);
    rect(216,875,21,16,3,shades[2]);rect(217,876,19,14,2,0x0d3542);
    box(225,891,3,2,shades[2]);box(221,893,11,1,shades[2]);
    int p[]={218,884,222,884,224,879,227,887,230,882,232,884,234,884};
    for(int i=0;i<12;i+=2)stroke(p[i],p[i+1],p[i+2],p[i+3],1,shades[2]);
    for(int i=-1;i<=1;i++)for(int j=-1;j<=1;j++)if(i||j)
        dot(271+i*(j?6:8),884+j*(i?6:8),2,shades[3]);
    dot(271,884,8,shades[3]);dot(271,884,5,bg);dot(271,884,3,shades[3]);
    for(int k=0;k<4;k++)if(desk.windows[k].visible)
        box(125+k*44,897,27,3,foreground()==k?DESK_ACCENT:0x706885);
    begin_layer();
    viewport.x=screen.width-viewport.w;
    char value[50];
    if(desk.locks&2)str(890,889,15,DESK_ACCENT,"CAPS");
    if(!(desk.locks&1))str(853,889,15,DESK_DIM,"NAV");
    if(desk.locks&4)str(945,889,15,DESK_ACCENT,"SCROLL");
    if(panel.identify)str(710,889,15,DESK_ACCENT,"Identified");
    if(panel.mbps)str(1034,889,15,DESK_DIM,panel.mbps==1000?"1 Gbps":"Ethernet");
    rect(1144,878,16,10,2,0xffbe88);box(1145,879,14,8,bg);
    box(1151,888,2,2,0xffbe88);box(1148,890,8,1,0xffbe88);
    ui_ip(value);
    label(1171,889,1334,15,ink,value);
    dot(1342,884,4,panel.ssh>0?GREEN:WARM);
    label(1353,889,1445,15,ink,panel.ssh>0?"SSH 2222":panel.phase==NET_ONLINE?"SSH off":"Offline");
    box(1446,875,1,18,0x514259);
    append_text(number(value,panel.temperature)," \260C");
    label(1462,889,1526,15,ink,panel.temperature?value:"--");
    if(!desk.clock_off)str(1534,889,16,ink,desk.time);
    viewport=(Damage){0,0,desktop_view.w*4/3,desktop_view.h*4/3};
    for(int k=0;k<4;k++){
        begin_layer();
        int x=48,y=39+82*k;
        if(desk.icon==k&&foreground()<0)box(x-41,y-24,82,65,DESK_SEL);
        if(k==0){
            rect(x-15,y-12,14,7,2,0xf1962e);
            rect(x-15,y-9,30,21,3,0xe4862a);
            rect(x-13,y-6,26,7,2,0xfff4ce);
            rect(x-15,y-3,30,15,3,shades[0]);
            box(x-13,y-3,26,1,0xffda8c);
        }
        if(k==1){
            rect(x-15,y-12,30,25,4,shades[1]);rect(x-13,y-8,26,19,2,0x102340);
            stroke(x-8,y-3,x-4,y+1,2,ink);stroke(x-4,y+1,x-8,y+5,2,ink);
            box(x,y+4,8,2,0x76dfff);
        }
        if(k==2){
            rect(x-15,y-13,30,23,4,shades[2]);rect(x-13,y-11,26,19,2,0x0d3542);
            box(x-1,y+10,3,3,shades[2]);box(x-7,y+12,15,2,shades[2]);
            int a[]={-11,0,-7,0,-4,-6,0,4,4,-3,6,0,10,0};
            for(int i=0;i<12;i+=2)stroke(x+a[i],y+a[i+1],x+a[i+2],y+a[i+3],2,shades[2]);
        }
        if(k==3){
            for(int i=-1;i<=1;i++)for(int j=-1;j<=1;j++)if(i||j)
                dot(x+i*(j?8:11),y+j*(i?8:11),3,shades[3]);
            dot(x,y,11,shades[3]);dot(x,y,7,bg);dot(x,y,4,shades[3]);
        }
        int advance=0;
        for(const char *c=names[k];*c;c++)advance+=glyphs[*c-32].advance;
        int left=x-(advance*14+64)/128;
        label(left+1,y+33,150,14,0x16112e,names[k]);
        label(left,y+32,150,14,0xffffff,names[k]);
    }
}

static void button(int x,int y,int w,const char *s,int active){
    box(x,y,w,27,active?DESK_SEL:DESK_BAR);
    label(x+10,y+19,x+w-6,16,active?DESK_ACCENT:FG,s);
}
static void side_button(int x,int y,const char *s,int active){
    if(active){box(x,y,158,32,DESK_SEL);box(x,y+6,3,20,DESK_ACCENT);}
    label(x+14,y+22,x+155,17,active?FG:DESK_DIM,s);
}
static const char *const locations[]={"/","/workspace","/efi","/usb","/usb2","/usb3","/usb4","/usb5","/usb6","/usb7","/usb8"};
static void titlebar(int id,Bounds b,int focus){
    int x=b.x,y=b.y,w=b.w,h=b.h;
    begin_layer();
    box(x-2,y-2,w+4,h+4,focus?0x647294:DESK_EDGE);
    box(x,y,w,h,DESK_BG);
    box(x,y,w,TITLE_H,focus?0x272942:DESK_BAR);
    box(x+12,y+8,11,11,shades[id]);
    label(x+32,y+20,x+w-160,18,FG,names[id]);
    box(x+w-117,y+18,13,2,FG);
    box(x+w-73,y+8,14,12,FG);box(x+w-71,y+10,10,8,focus?0x272942:DESK_BAR);
    if(desk.windows[id].full){box(x+w-69,y+5,14,2,FG);box(x+w-56,y+5,2,11,FG);}
    stroke(x+w-27,y+9,x+w-17,y+19,2,0xffb7b4);
    stroke(x+w-27,y+19,x+w-17,y+9,2,0xffb7b4);
    box(x,y+h-30,w,30,DESK_BAR);
    if(!desk.windows[id].full){
        stroke(x+w-16,y+h-4,x+w-4,y+h-16,1,DESK_DIM);
        stroke(x+w-9,y+h-4,x+w-4,y+h-9,1,DESK_DIM);
    }
}
static void nav(int id,Bounds b){
    int x=b.x,y=b.y+TITLE_H,w=b.w;
    begin_layer();
    box(x,y,w,NAV_H,0x141829);
    button(x+8,y+6,32,"<",0);button(x+44,y+6,32,">",0);
    button(x+80,y+6,32,"^",0);
    box(x+120,y+6,w-230,27,0x222945);
    if(id==APP_FILES){
        unsigned n=str_count(browser.path);
        char path[100];const char *view=browser.path;
        if(n>96){append_text(append_text(path,"..."),browser.path+n-93);view=path;}
        label(x+130,y+25,x+w-120,16,FG,view);
        button(x+w-101,y+6,91,"Refresh",0);
    }else{
        char s[64];append_text(append_text(s,"Settings  /  "),sections[desk.section]);
        label(x+130,y+25,x+w-120,16,FG,s);
        button(x+w-101,y+6,91,"Desktop",0);
    }
    box(x,y+NAV_H,SIDE,b.h-TITLE_H-NAV_H-30,0x151c30);
    box(x+SIDE-1,y+NAV_H,1,b.h-TITLE_H-NAV_H-30,DESK_EDGE);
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
static void draw_files(Bounds b){
    nav(APP_FILES,b);
    int x=b.x+SIDE+15,y=b.y+TITLE_H+NAV_H,edge=b.x+b.w-18;
    for(int i=0;i<11;i++){
        const char *s=i?locations[i]:"This PC";
        if(i>=3&&!browser_drives[i-3])continue;
        side_button(b.x+9,y+10+i*33,s,same_text(browser.path,locations[i]));
    }
    begin_layer();
    if(browser.mode==FILE_VIEW){
        label(x,y+28,edge,19,DESK_ACCENT,browser.items[browser.sel].name);
    }else{
        button(x,y+6,112,"New folder",0);button(x+117,y+6,92,"Rename",0);
        button(x+214,y+6,78,"Delete",0);
        button(edge-183,y+6,98,"Previous",browser.page>0);
        button(edge-80,y+6,75,"Next",browser.more);
    }
    int rows=file_rows();
    for(int j=0;j<rows;j++){
        int idx=j+browser.offset,yy=y+39+j*32;
        if(browser.mode==FILE_VIEW){
            if(idx<browser.lines)label(x,yy+21,edge-10,16,FG,browser.preview[idx]);
            continue;
        }
        if(idx>=browser.count)break;
        Item *f=browser.items+idx;
        if(idx==browser.sel)box(x-4,yy,edge-x-4,31,DESK_SEL);
        if(f->dir){box(x+6,yy+8,8,4,0xe59539);box(x+6,yy+11,17,12,shades[0]);}
        else{box(x+8,yy+7,13,17,BLUE);box(x+10,yy+12,9,2,DESK_BAR);}
        char name[54];
        copy_text(name,sizeof name,f->name);
        if(f->name[0]&&str_count(f->name)>=sizeof name)append_text(name+50,"...");
        label(x+35,yy+21,edge-205,17,FG,name);
        label(edge-194,yy+21,edge-120,15,DESK_DIM,f->dir?"Folder":"File");
        if(!f->dir){
            char val[40];
            if(f->size<1024)append_text(number(val,(unsigned)f->size)," B");
            else if(f->size<(1ULL<<20))append_text(number(val,(unsigned)(f->size>>10))," KiB");
            else capacity(val,f->size,f->size<(1ULL<<30));
            label(edge-112,yy+21,edge-6,15,DESK_DIM,val);
        }
    }
    scrollbar(edge,y+39,rows*32,browser.offset,browser.mode==FILE_VIEW?browser.lines:browser.count,rows);
    statusbar(b,browser.status);
    if(browser.mode>=FILE_PATH){
        static const char *const prompts[]={"Open folder","New folder","Rename","Delete permanently?"};
        x=b.x+b.w/2-270;y=b.y+b.h/2-80;
        box(x-1,y-1,542,162,DESK_EDGE);box(x,y,540,160,DESK_BAR);
        label(x+20,y+35,x+522,20,FG,prompts[browser.mode-FILE_PATH]);
        box(x+18,y+53,504,36,BG);
        draw_edit(browser.editor,browser.edit,x+26,y+78,x+515,17,
                  browser.mode!=FILE_REMOVE&&!browser.cancel&&foreground()==APP_FILES);
        button(x+314,y+110,88,"Cancel",browser.cancel);
        button(x+410,y+110,110,browser.mode==FILE_REMOVE?"Delete":"OK",!browser.cancel);
    }
}
static void draw_terminal(Bounds b){
    int x=b.x+20,y=b.y+TITLE_H+30,end=b.x+b.w-20;
    int rows=clamp_value((b.h-134)/24,1,20),available_lines=term.written>96?96:term.written;
    int last=term.written-term.scroll,first=last-rows;
    if(first<term.written-available_lines)first=term.written-available_lines;
    begin_layer();
    for(int i=first;i<last;i++){
        const char *s=term.lines[i%96];
        label(x,y,end,17,s[0]=='>'?BLUE:FG,s);y+=24;
    }
    y=b.y+b.h-52;
    box(x-6,y-23,b.w-28,34,0x0b111f);
    label(x,y,x+20,18,GREEN,">");
    draw_edit(term.editor,term.input,x+22,y,end,18,foreground()==APP_CONSOLE);
    statusbar(b,"Local console     /     help for commands     /     Up to recall     /     PgUp and PgDn to scroll");
}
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
    int x=b.x+30,y=b.y+TITLE_H+48,w=b.w-60;
    char v[56];
    label(x,y,x+290,25,FG,"Activity");
    append_text(decimal(v,(panel.mhz+5)/10)," GHz");
    label(x+w-260,y,x+w-130,22,BLUE,panel.mhz?v:"--");
    append_text(number(v,panel.temperature)," \260C");
    label(x+w-110,y,x+w,22,WARM,panel.temperature?v:"--");
    int step=(b.h-158)/5;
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
        unsigned c=k==4?0xf482ab:shades[k];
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

static void prop(int x,int y,int end,const char *key,const char *value){
    label(x,y,x+185,17,DESK_DIM,key);label(x+198,y,end,18,FG,value);
}
static void draw_settings(Bounds b){
    nav(APP_SETTINGS,b);
    int x=b.x+SIDE+26,y=b.y+TITLE_H+NAV_H,end=b.x+b.w-18;
    char v[84];
    for(int j=0;j<6;j++)side_button(b.x+9,y+10+j*39,sections[j],j==desk.section);
    begin_layer();
    label(x,y+47,end,28,FG,sections[desk.section]);
    box(x,y+65,end-x,1,DESK_EDGE);
    y+=105;
    switch(desk.section){
    case 0:
        prop(x,y,end,"Computer","Dell OptiPlex 3050");
        prop(x,y+40,end,"Version","Native " NATIVE_VERSION "   /   Bare metal");
        prop(x,y+80,end,"Processor","Intel Core i5-6500T");
        append_text(decimal(v,(unsigned)((panel.ram[60]*100+128)/256))," MiB");
        prop(x,y+120,end,"Native RAM",v);
        capacity(v,panel.ram_free*4096,0);
        prop(x,y+160,end,"Free RAM",v);
        append_text(number(v,desk.up)," seconds");
        prop(x,y+200,end,"Uptime",v);
        button(x,y+230,146,"Open Monitor",0);
        break;
    case 1:
        number(append_text(number(v,screen.width)," x "),screen.height);
        prop(x,y,end,"Resolution",v);
        prop(x,y+40,end,"Renderer","CPU   /   Changed pixels");
        prop(x,y+80,end,"Wallpaper",!desk.wall?"Unavailable":desk.solid?"Solid":"Alpine");
        button(x,y+115,126,"Alpine",!desk.solid);
        button(x+135,y+115,126,"Solid",desk.solid);
        button(x+270,y+115,166,desk.clock_off?"Show clock":"Hide clock",0);
        break;
    case 2:
        ui_ip(v);prop(x,y,end,"IPv4   /   DHCP",v);
        append_text(number(v,panel.mbps)," Mbps");
        prop(x,y+40,end,"Ethernet",panel.mbps?v:"No link");
        prop(x,y+80,end,"SSH / SFTP",panel.ssh==2?"Connected   /   2222":panel.ssh==1?"Listening   /   2222":"Offline");
        number(v,desk.rx);prop(x,y+120,end,"Received",v);
        number(v,desk.tx);prop(x,y+160,end,"Sent",v);
        number(v,desk.acks);prop(x,y+200,end,"Leases",v);
        break;
    case 3:
        for(int k=0;k<4;k++){
            if(k>=2&&!panel.drive[k])continue;
            char name[36];
            if(k<2)append_text(name,k?"EFI":"Workspace");
            else{
                char *tag=number(append_text(name,"USB "),panel.drive[k]);
                if(panel.state[k]==3||!panel.state[k])append_text(tag,panel.state[k]?"   RW":"   RO");
            }
            if(panel.total[k]&&(k<2||panel.state[k]==0||panel.state[k]==3)){
                char *s=capacity(v,panel.available[k],k==1);
                s=capacity(append_text(s," free / "),panel.total[k],k==1);
                if(panel.available[k]<=panel.total[k]){
                    unsigned used=(unsigned)((panel.total[k]-panel.available[k])*100/panel.total[k]);
                    append_text(number(append_text(s,"   "),used),"% used");
                }
            }else append_text(v,panel.state[k]==4?"Safe to remove":"Unavailable");
            prop(x,y+k*42,end,name,v);
        }
        button(x,y+180,128,"Open Files",0);
        break;
    case 4:
        prop(x,y,end,"Processor","Intel Core i5-6500T");
        append_text(number(v,panel.mhz)," MHz");
        prop(x,y+40,end,"Active clock",panel.mhz?v:"--");
        append_text(number(v,desk.last_target)," MHz");
        prop(x,y+80,end,"Shared request",desk.last_target?v:"Unavailable");
        append_text(number(v,panel.temperature)," \260C");
        prop(x,y+120,end,"Temperature",panel.temperature?v:"--");
        button(x,y+150,116,"-100 MHz",0);button(x+125,y+150,116,"+100 MHz",0);
        button(x+250,y+150,96,"Max",0);button(x+355,y+150,120,"Monitor",0);
        break;
    case 5:
        if(desk.key_test){
            prop(x,y,end,"Keyboard test","F11 to finish");
            label(x,y+50,end,18,DESK_ACCENT,*desk.held_keys?desk.held_keys:"Press any key");
            prop(x,y+110,end,"Caps Lock",desk.locks&2?"On":"Off");
            prop(x,y+150,end,"Num Lock",desk.locks&1?"On":"Off");
            prop(x,y+190,end,"Scroll Lock",desk.locks&4?"On":"Off");
            break;
        }
        if(!desk.devices)label(x,y,end,18,DESK_DIM,"No USB devices");
        for(unsigned i=0;i<desk.devices;i++)label(x,y+i*32,end,17,FG,desk.usb[i]);
        break;
    }
    static const char *const foot[]={"Enter  Open Monitor","A  Alpine     S  Solid     C  Clock",
        "Link and address update automatically","Enter  Open Files",
        "Left / Right  Adjust target     M  Max     Enter  Monitor","F11  Toggle keyboard test"};
    statusbar(b,foot[desk.section]);
}
static int menu_items(void){
    return desk.menu==MENU_START?5:desk.menu==MENU_DESK?3:desk.menu==MENU_FILE?5:3;
}
static void popup(int menu,int x,int y,int owner){
    desk.menu=menu;desk.item=0;desk.owner=owner;
    desk.menu_x=clamp_value(x,2,desktop_width-225);
    desk.menu_y=clamp_value(y,2,task_y-menu_items()*35-14);
}
static void draw_popup(void){
    if(!desk.menu)return;
    const char *const start[]={"Files","Console","Monitor","Settings","Show desktop"};
    const char *const home[]={"Display settings","System settings","Show desktop"};
    const char *const folder[]={"Refresh","New folder","Up"};
    const char *const file[]={"Open","New folder","Rename","Delete...","Refresh"};
    const char *const window[]={"Minimize",desk.windows[desk.owner].full?"Restore":"Maximize","Close"};
    const char *const *v=desk.menu==MENU_START?start:desk.menu==MENU_DESK?home:desk.menu==MENU_FILE?file:desk.menu==MENU_FOLDER?folder:window;
    int x=desk.menu_x,y=desk.menu_y;
    begin_layer();box(x-2,y-2,224,menu_items()*35+16,DESK_EDGE);
    box(x,y,220,menu_items()*35+12,DESK_BAR);
    for(int i=0;i<menu_items();i++){
        button(x+8,y+9+35*i,204,v[i],i==desk.item);
        if(desk.menu==MENU_START){
            char key[8];number(append_text(key,"F"),i==4?12:i+2);
            label(x+173,y+28+35*i,x+213,15,DESK_DIM,key);
            if(i<4)box(x+8,y+16+35*i,3,13,shades[i]);
        }
    }
}
static void desktop_draw(void){
    if(!desk.showing)return;
    begin_frame();
    viewport=desktop_view;
    desktop_base();
    viewport=desktop_view;
    int first=0,top=foreground();
    for(int j=APPS-1;j>=0;j--){
        int id=desk.order[j];
        if(shown(id)&&desk.windows[id].full){first=j;break;}
    }
    for(int j=first;j<APPS;j++){
        int id=desk.order[j];
        if(!shown(id))continue;
        Bounds b=desk.windows[id].b;
        titlebar(id,b,top==id);
        if(id==APP_FILES)draw_files(b);
        if(id==APP_CONSOLE)draw_terminal(b);
        if(id==APP_MONITOR)draw_monitor(b);
        if(id==APP_SETTINGS)draw_settings(b);
    }
    draw_popup();viewport=(Damage){0};draw_pointer(&panel);
    panel_valid=present_frame(!panel_valid,raster_span);
    if(!panel_valid)desk.errors++;
    desk.dirty=0;
}
