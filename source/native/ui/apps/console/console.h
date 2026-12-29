// Local command interpreter. Share board, CPU and mount services without
// running an SSH client or giving boot-variable access to a local keyboard.
static struct {
    char lines[96][77],input[74],previous[74];
    int written,scroll;Editor editor;
} term;
static void terminal_line(const char *s){
    char *row=term.lines[term.written%96];
    copy_text(row,77,s);term.written=(term.written+1)%192;
    if(!term.written)term.written=96;
    term.scroll=0;
}
static void terminal_text(const char *s){
    char tmp[77];
    while(*s){
        unsigned n=0;
        while(*s&&*s!='\n'&&n<76){
            if(*s!='\r')tmp[n++]=*s;
            s++;
        }
        if(*s=='\n')s++;
        tmp[n]=0;terminal_line(tmp);
    }
}
static void terminal_report(unsigned code){
    unsigned char buf[3072];
    int n=ui_diagnostic(code,buf,sizeof buf-1);
    if(n<0)n=-n;
    if(!n||n>=(int)sizeof buf){terminal_line("Unavailable");return;}
    buf[n]=0;terminal_text((char*)buf);
}
#ifdef NATIVE_ELAPSED_HOST_H
#include "packages/list.h"
static void terminal_store(const char *cmd){
    if(same_text(cmd,"refresh"))store_action(0,3);
    else if(same_text(cmd,"list")){
        for(unsigned i=0;i<STORE_ROWS;i++){
            char line[80],*p=append_text(line,store_ids[i]);
            p=number(append_text(p,"  installed "),store_installed(i));
            number(append_text(p,"  available "),store_available(i));
            terminal_line(line);
        }
    }else{
        unsigned op=0;
        if(begins(cmd,"install ")){op=1;cmd+=8;}
        else if(begins(cmd,"update ")){op=1;cmd+=7;}
        else if(begins(cmd,"remove ")){op=2;cmd+=7;}
        unsigned i=0;
        while(i<STORE_ROWS&&!same_text(cmd,store_ids[i]))i++;
        if(!op||i==STORE_ROWS){
            terminal_line("store list | refresh | install NAME | update NAME | remove NAME");
            char names[77],*p=append_text(names,"Names");
            for(unsigned j=0;j<STORE_ROWS;j++)
                p=append_text(append_text(p,"   "),store_ids[j]);
            terminal_line(names);
            return;
        }
        store_action(i,op);
    }
    terminal_line(store_status);
}
static char *elapsed_count(char *p,uint64_t value){
    if(value>=10)p=elapsed_count(p,value/10);
    *p++='0'+value%10;*p=0;return p;
}
static void terminal_elapsed(void){
    char line[100],*p=number(append_text(line,"Live timers "),elapsed.live);
    p=number(append_text(p,"   alarms "),elapsed.alarms);
    p=number(append_text(p,"   host bytes "),sizeof elapsed);
    elapsed_count(append_text(p,"   skipped "),elapsed.skipped);
    terminal_line(line);
    p=elapsed_count(append_text(line,"Max delay "),elapsed.worst_late);
    p=elapsed_count(append_text(p," ticks   max step "),elapsed.worst_step);
    append_text(p," ticks");terminal_line(line);
#ifndef PANEL_TEST
    number(append_text(line,"Private app bytes "),elapsed_memory());
    terminal_line(line);
#endif
}
#endif
#ifdef NATIVE_TIMER_H
#include "app.h"
#endif
#ifdef NATIVE_X64_HOST
#include "drivers.h"
#endif
static void terminal_run(void){
    char v[120],*p;
    char *s=term.previous;
    copy_text(s,sizeof term.previous,term.input);term.input[0]=0;edit_reset(&term.editor,term.input,0);
    append_text(append_text(v,"> "),s);terminal_line(v);
    if(!*s)return;
    if(same_text(s,"clear"))term.written=0;
    else if(same_text(s,"help")){
        terminal_line(UI_FREQ_CONTROL?"status   net   cpu   temp   freq [MHz|max]   mem   fs   ls [path]":
                                     "status   net   cpu   temp   freq   mem   fs   ls [path]");
        terminal_line("board    usb   gpu   audio   wifi   pci   rtc    sensors    sata   watchdog");
        terminal_line("dma    All channels | dma reads N (both), desktop N or remote N (0..3)");
        terminal_line("files    computer    notepad    monitor    settings    clear    exit");
        terminal_line("elapsed [stats]    store [list | refresh | install | update | remove]");
#ifdef NATIVE_TIMER_H
        terminal_app_help();
#endif
#ifdef NATIVE_X64_HOST
        terminal_line("driver    Load, replace or inspect a local driver. Type driver for help.");
#endif
    }else if(same_text(s,"exit"))win_action(APP_CONSOLE,WIN_CLOSE);
    else if(same_text(s,"files"))nav_open(GO_HOME);
    else if(same_text(s,"computer"))nav_open(GO_COMPUTER);
    else if(same_text(s,"notepad"))nav_open(APP_NOTEPAD);
    else if(same_text(s,"monitor"))nav_open(APP_MONITOR);
    else if(same_text(s,"settings"))nav_open(GO_SETTINGS+SEC_SYSTEM);
    else if(same_text(s,"elapsed"))nav_open(GO_ELAPSED);
    else if(same_text(s,"store"))nav_open(APP_STORE);
#ifdef NATIVE_X64_HOST
    else if(same_text(s,"driver")||begins(s,"driver "))terminal_driver(s[6]?s+7:"");
#endif
#ifdef NATIVE_TIMER_H
    else if(same_text(s,"app")||begins(s,"app "))terminal_app(s[3]?s+4:"");
#endif
#ifdef NATIVE_ELAPSED_HOST_H
    else if(same_text(s,"elapsed stats"))terminal_elapsed();
    else if(begins(s,"store "))terminal_store(s+6);
#endif
    else if(same_text(s,"ls")||begins(s,"ls ")){
        unsigned h,a[3];char name[257]={0};
        if(!ws_idle()||ws_open(s[2]?s+3:"/",64,&h)){terminal_line("Folder unavailable or busy");return;}
        for(unsigned i=0;i<64;i++){
            if(ws_next(h,name,a))break;
            terminal_line(name);
            if(i==63)terminal_line("First 64 entries shown. Use Files for more.");
        }
        ws_close(h);
    }else if(same_text(s,"net")||same_text(s,"status")){
        if(s[0]=='s'){
            terminal_line("Native " NATIVE_VERSION "   /   Bare metal   /   Boot services exited");
            append_text(number(append_text(v,"Uptime "),desk.up)," s");terminal_line(v);
        }
        ui_ip(v);p=append_text(v+str_count(v),"   ");p=number(p,panel.mbps);
        p=append_text(p," Mbps   RX ");p=number(p,desk.rx);number(append_text(p,"   TX "),desk.tx);terminal_line(v);
    }else if(same_text(s,"fs")){
        for(int i=0;i<4;i++)if(panel.total[i]){
            p=append_text(v,i==0?"Workspace  ":i==1?"EFI  ":"USB  ");
            p=capacity(p,panel.available[i],i==1);p=append_text(p," free / ");
            capacity(p,panel.total[i],i==1);terminal_line(v);
        }
    }else if(same_text(s,"cpu")||same_text(s,"temp")||same_text(s,"freq")||begins(s,"freq ")){
        if(begins(s,"freq ")){
            if(!UI_FREQ_CONTROL){terminal_line("Frequency is read-only on this build.");return;}
            unsigned mhz=0;const char *t=s+5;
            if(same_text(t,"max"))mhz=PLATFORM_FREQ_MAX;
            else if(str_count(t)<=4)while(*t>='0'&&*t<='9')mhz=mhz*10+(*t++-'0');
            if((*t&&!same_text(s+5,"max"))||mhz<PLATFORM_FREQ_MIN||mhz>PLATFORM_FREQ_MAX||mhz%PLATFORM_FREQ_STEP||!ui_frequency(mhz)){
                terminal_line("Use freq " PROFILE_TEXT(PLATFORM_FREQ_MIN) ".." PROFILE_TEXT(PLATFORM_FREQ_MAX) " in " PROFILE_TEXT(PLATFORM_FREQ_STEP) " MHz steps. Hardware may limit requests.");return;
            }
        }
        else if(UI_FREQ_CONTROL&&!ui_frequency(0))desk.last_target=0;
        p=append_text(v,"Core 0   ");
        p=panel.mhz?append_text(number(p,panel.mhz)," MHz"):append_text(p,"--");
        p=append_text(p,"   /   ");
        p=panel.temperature?append_text(number(p,panel.temperature)," C"):append_text(p,"--");
        if(UI_FREQ_CONTROL&&desk.last_target)
            append_text(number(append_text(p,"   /   Target "),desk.last_target)," MHz");
        terminal_line(v);
    }else{
        if(begins(s,"dma ")){
            static const char *const names[]={"reads ","desktop ","remote "};
            for(unsigned i=0;i<3;i++){
                const char *p=names[i],*n=s+4;
                while(*p&&*p==*n){p++;n++;}
                if(!*p&&*n>='0'&&*n<='3'&&!n[1]){terminal_report(56+4*i+(*n-'0'));return;}
            }
        }
        static const char *const keys[]={"pci","mem","rtc","board","sensors","watchdog","sata","usb","audio","wifi","wifi verify","wifi init","audio test","audio pins","wifi scan","gpu","dma"};
        static const unsigned codes[]={1,3,5,6,7,8,9,10,43,44,45,46,47,49,50,53,55};
        _Static_assert(sizeof keys/sizeof keys[0]==sizeof codes/sizeof codes[0],"diagnostic keys");
        for(unsigned i=0;i<sizeof keys/sizeof keys[0];i++)if(same_text(s,keys[i])){terminal_report(codes[i]);return;}
        terminal_line("Unknown command. Type help.");
    }
}
static Scroll console_scroll(Bounds b){
    int rows=clamp_value((b.h-134-MENU_BAR_H)/24,1,20);
    return scroll_rows(b,b.y+APP_TOP+12,24,rows,term.written>96?96:term.written,&term.scroll,1);
}
static int terminal_close(void){
    term.input[0]=0;term.editor=(Editor){0};return 1;
}
static void terminal_key(int k,int mods){
    if(k==HID_ESC&&!term.input[0]){win_action(APP_CONSOLE,WIN_CLOSE);return;}
    if(k==HID_ENTER||k==HID_KP_ENTER)terminal_run();
    else if(k==HID_UP||k==HID_DOWN||k==HID_ESC){
        copy_text(term.input,sizeof term.input,k==HID_UP?term.previous:"");edit_reset(&term.editor,term.input,0);
    }
    else if(k==HID_TAB){
        static const char *const commands[]={"help","status","net","cpu","temp","freq","mem","fs","ls","app",
#ifdef NATIVE_X64_HOST
            "driver",
#endif
            "dma","board","usb","audio","wifi","pci","rtc","sensors","sata","watchdog","files","computer","notepad","monitor","settings","elapsed","store","clear","exit"};
        const char *match=NULL;
        for(unsigned j=0;j<sizeof commands/sizeof commands[0];j++)if(begins(commands[j],term.input)){
            if(match)return;
            match=commands[j];
        }
        if(match){copy_text(term.input,sizeof term.input,match);edit_reset(&term.editor,term.input,0);}
    }
    else if(k==HID_PAGE_UP||k==HID_PAGE_DOWN||((mods&MOD_CTRL)&&(k==HID_HOME||k==HID_END)))
        scroll_key(console_scroll(desk.windows[APP_CONSOLE].b),k);
    else if((mods&MOD_CTRL)&&k==HID_L){term.written=0;term.scroll=0;}
    else line_edit(&term.editor,term.input,sizeof term.input,k,mods);
}

static int draw_terminal(Bounds b){
    int x=b.x+20,y=b.y+APP_TOP+30,end=b.x+b.w-20;
    Scroll scroll=console_scroll(b);
    int rows=scroll.rows,available_lines=term.written>96?96:term.written;
    int last=term.written-term.scroll,first=last-rows;
    if(first<term.written-available_lines)first=term.written-available_lines;
    if(!body_row)begin_layer();
    y+=body_row*24;
    for(int i=first+body_row;i<last;i++){
        const char *s=term.lines[i%96];
        label(x,y,end-8,17,s[0]=='>'?BLUE:FG,s);y+=24;
        if(body_pause(i-first+1))return 0;
    }
    scroll_draw(scroll);
    y=b.y+b.h-52;
    box(x-6,y-23,b.w-28,34,0x0b111f);
    label(x,y,x+20,18,GREEN,">");
    draw_edit(term.editor,term.input,x+22,y,end,18,foreground()==APP_CONSOLE);
    statusbar(b,"Local console     /     help for commands     /     Up to recall     /     PgUp and PgDn to scroll");
    return 1;
}
