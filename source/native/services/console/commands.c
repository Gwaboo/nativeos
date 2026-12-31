// Session-local command state. No globals shared by primary and observer.
#include <string.h>
#include "../reports/format.h"

unsigned lab_board_command(const char *,size_t,int);
int lab_board(unsigned,uint8_t *,unsigned);
void lab_board_cancel(unsigned);
void lab_display(unsigned);
int lab_can_reboot(void);
int lab_wifi_select(const uint8_t *,size_t);
int lab_store_parse(const char *,size_t,uint8_t *);
int lab_store(unsigned,unsigned,uint8_t *,unsigned);
uint8_t lab_cpu_count(void);
int lab_core_reply(unsigned,unsigned,int,uint64_t *,uint8_t *,unsigned);
int lab_monitor(unsigned,int,uint64_t *,uint8_t *,unsigned);
void lab_sample_cancel(void);
unsigned lab_freq_parse(const uint8_t *,size_t);
int lab_clock_reply(unsigned,uint32_t *,uint64_t *,uint8_t *,unsigned);
int file_command(const uint8_t *,unsigned,uint8_t *,unsigned *);

typedef struct {const char *p;unsigned n;} Span;
static int whitespace(char c){return c==' '||(c>=9&&c<=13&&c!=11);}
static Span token(Span *s){
    while(s->n&&whitespace(*s->p)){s->p++;s->n--;}
    unsigned n=0;
    while(n<s->n&&!whitespace(s->p[n]))n++;
    Span part={s->p,n};
    s->p+=n;s->n-=n;
    return part;
}
#define IS(s,v) ((s).n==sizeof(v)-1&&!memcmp((s).p,v,sizeof(v)-1))
#define PREFIX(s,v) ((s).n>=sizeof(v)-1&&!memcmp((s).p,v,sizeof(v)-1))
enum { UNKNOWN,READ,CLOCK,CPU,ALL,BOARD,STORE,FILES,BOOT,WIFI,JOIN,HELP,
       IDENTIFY,CLEAR,NO_RESET,REBOOT,POWER_OFF,QUIT };
enum { PARK,DONE,AGAIN };
typedef struct {
    uint64_t counters[13];
    unsigned state[4],kind,arg,op,started;
    unsigned io,allowed,provision,power,quit,status,len,files;
} Command;
static void core_args(Command *c,Span s){
    c->kind=CPU;c->arg=255;
    token(&s);
    Span id=token(&s),act=token(&s),mode=token(&s);
    if(!id.n||id.n>2||token(&s).n)return;
    unsigned n=0;
    for(unsigned i=0;i<id.n;i++){
        unsigned d=id.p[i]-'0';
        if(d>9)return;
        n=n*10+d;
    }
    if(IS(act,"start")){
        if(!mode.n||IS(mode,"xorshift"))c->op=1;
        else if(IS(mode,"fir"))c->op=2;
        else return;
    }else if(mode.n)return;
    else if(IS(act,"benchmark"))c->op=3;
    else if(IS(act,"stop"))c->op=4;
    else if(act.n&&!IS(act,"status"))return;
    c->arg=n;
}
void console_parse(Command *c,const char *line,unsigned n){
    Span s={line,n};
    if(IS(s,"store")||PREFIX(s,"store ")){
        uint8_t index=0;
        int op=lab_store_parse(line+5,n-5,&index);
        if((unsigned)op<=3){c->kind=STORE;c->op=op;c->arg=index;}
    }else if(IS(s,"reboot"))c->kind=lab_can_reboot()?REBOOT:NO_RESET;
    else if(IS(s,"poweroff"))c->kind=POWER_OFF;
#ifndef NATIVE_PORTABLE
    else if(IS(s,"boot")||PREFIX(s,"boot "))c->kind=BOOT;
#endif
    else if(IS(s,"ls")||PREFIX(s,"ls ")||IS(s,"cat")||PREFIX(s,"cat ")||
            IS(s,"write")||PREFIX(s,"write ")||IS(s,"save")||PREFIX(s,"save "))c->kind=FILES;
    else if(IS(s,"cores"))c->kind=ALL;
    else if(IS(s,"core")||PREFIX(s,"core "))core_args(c,s);
    else if(IS(s,"freq")||PREFIX(s,"freq ")){
        c->kind=CLOCK;
        if(n>5){
            unsigned i=5;
            while(i<n&&whitespace(line[i]))i++;
            c->arg=lab_freq_parse((const uint8_t *)line+i,n-i);
        }
    }else if(n>=13&&n<=44&&PREFIX(s,"wifi select "))c->kind=WIFI;
    else if(IS(s,"wifi join"))c->kind=JOIN;
    else if(PREFIX(s,"eject ")||PREFIX(s,"check ")){
        Span m={line+6,n-6};
        if(IS(m,"/usb")||(m.n==5&&PREFIX(m,"/usb")&&m.p[4]>='2'&&m.p[4]<='8')){
            c->kind=BOARD;c->arg=(line[0]=='e'?12:20)+(m.n==5?m.p[4]-'1':0);
        }
    }else if(IS(s,"identify"))c->kind=IDENTIFY;
    else if(IS(s,"clear"))c->kind=CLEAR;
    else if(IS(s,"help"))c->kind=HELP;
    else if(IS(s,"exit")||IS(s,"quit"))c->kind=QUIT;
    else{
        static const char *const names[]={"cpu","temp","jitter","limits","irq latency","irq","status","net","clocks"};
        for(unsigned i=0;i<sizeof names/sizeof *names;i++){
            if(n==strlen(names[i])&&!memcmp(line,names[i],n)){
                c->kind=READ;c->arg=i==8?5:i;
                break;
            }
        }
        if(!c->kind&&(c->arg=lab_board_command(line,n,0)))c->kind=BOARD;
    }
    c->allowed=(c->kind==READ&&c->arg>=5)||c->kind==HELP||c->kind==QUIT;
    c->io=c->kind==WIFI||c->kind==BOARD||c->kind==BOOT||c->kind==STORE||c->kind==FILES;
    c->provision=c->kind==JOIN;c->files=c->kind==FILES;
    c->power=c->kind==REBOOT?1:c->kind==POWER_OFF?2:0;
    c->quit=c->kind==QUIT;
}
static int batched(unsigned code){return (code>=20&&code<=27)||code==52;}
void console_cancel(Command *c){
    if(c->kind==BOARD&&c->started&&batched(c->arg))lab_board_cancel(c->arg);
    if(c->kind==READ&&c->started)lab_sample_cancel();
}
#ifndef NATIVE_PORTABLE
#include "boot.h"
#endif
static void report(Command *c,int n){
    if(n<0)c->status=1;
    unsigned size=n<0?0u-(unsigned)n:(unsigned)n;
    c->len+=size>8192-c->len?8192-c->len:size;
}
int console_step(Command *c,const uint8_t *line,unsigned len,uint8_t *out){
    Report text={out,0,8192},*r=&text;
    int n;
    switch(c->kind){
    case READ:
        n=lab_monitor(c->arg,!c->started,c->counters,out,8192);
        c->started=!n;
        if(!n)return PARK;
        report(c,n);return DONE;
    case CLOCK:
        if(c->arg==UINT32_MAX){
            c->status=2;SAY("Use freq to read the clock. Try freq 50% or freq max on supported CPUs.\r\n");break;
        }
        n=lab_clock_reply(c->arg,c->state,c->counters,out,8192);
        if(!n)return PARK;
        report(c,n);return DONE;
    case CPU:case ALL:{
        unsigned count=lab_cpu_count();
        if(c->arg>=count||(!c->arg&&c->op)){
            c->status=2;
            SAY(c->arg?"Use cores to list CPUs, or core ID start [xorshift|fir], benchmark, status or stop.\r\n":
                       "Core 0 runs the console and cannot take jobs.\r\n");
            break;
        }
        do{
            n=lab_core_reply(c->arg,c->op,c->kind==ALL,c->counters,out+c->len,8192-c->len);
            if(!n)return PARK;
            report(c,n);
            c->counters[0]=c->counters[1]=0;
        }while(c->kind==ALL&&++c->arg<count&&c->len<8192);
        return DONE;
    }
    case BOARD:
        // An observer can parse a command but never owns its cancellation.
        c->started=1;
        n=lab_board(c->arg,out,8192);
        if(!n&&batched(c->arg))return AGAIN;
        report(c,n);return DONE;
    case STORE:report(c,lab_store(c->arg,c->op,out,8192));return DONE;
    case FILES:
        n=file_command(line,len,out,c->state);
        if(!n)return AGAIN;
        report(c,n>0?n-1:n);return DONE;
#ifndef NATIVE_PORTABLE
    case BOOT:c->status=boot_reply((Span){(const char *)line,len},r);break;
#endif
    case WIFI:
        if(lab_wifi_select(line+12,len-12))SAY("Checking selected WPA2 network. Use wifi for status.\r\n");
        else{c->status=1;SAY("Radio busy or unavailable.\r\n");}
        break;
    case JOIN:SAY("Use the encrypted provisioning channel.\r\n");break;
    case IDENTIFY:lab_display(2);SAY("Identification banner on the local display.\r\n");break;
    case CLEAR:lab_display(3);SAY("Identification banner cleared.\r\n");break;
    case HELP:
#ifndef NATIVE_PORTABLE
        SAY("boot     UEFI boot settings, read/write/verify\r\n");
#endif
        SAY("store    list | refresh | install/update/remove NAME   See store list for names\r\n"
            "gpu      Connected monitors and hardware scanout\r\n"
            "desktop  Display state or display, files, computer, notepad, console, monitor, settings, sound, wifi, about, show\r\n"
            "audio    Devices and DMA status, audio test plays a short ping\r\n"
            "wifi     Radio status, wifi verify, wifi init, wifi scan (passive)\r\n"
            "board    Hardware and drivers\r\n"
            "driver check    Test bundled read-only PCI drivers\r\n"
            "io test  One second of paired read-only NVMe and USB checks\r\n"
            "sensors  CPU, PCH and power\r\n"
            "watchdog Report watchdog state\r\n"
            "sata     AHCI link status\r\n"
            "usb      Hot-plug, devices and USB interrupts\r\n"
            "check /usb[N]    Read-only exFAT allocation check\r\n"
            "eject /usb[N]    Flush and unmount a USB drive\r\n"
            "pci      Devices or pci bars\r\n"
            "mem      Page pool or mem test\r\n"
            "simd     Per-core vector checks and FIR timing\r\n"
            "mem copy       Warm RAM copy comparison\r\n"
            "mem latency    Dependent reads, 16 KiB to 32 MiB (cooperative batches)\r\n"
            "rtc      Boot clock plus elapsed time\r\n"
            "status   System and uptime\r\n"
            "cpu      Model, topology and frequency\r\n"
            "cores    Core jobs and load\r\n"
            "core N   start [xorshift|fir], status, benchmark or stop (see cores for IDs)\r\n"
            "freq [50%|max|MHz]    Active clock and target where supported\r\n"
            "temp     Thermal sensors and headroom\r\n"
            "limits   External PROCHOT, power and thermal limits\r\n"
            "irq      Local timers, Ethernet interrupts and idle time\r\n"
            "irq latency    Timer IRQ to foreground while awake, 100 ms\r\n"
            "jitter   100 ms live timer lateness and SMI count\r\n"
            "net      Ethernet counters\r\n"
            "nvme     NVMe boot device\r\n"
            "dma      NVMe queues | dma reads N (both), desktop N or remote N (0..3)\r\n"
            "fs       Workspace and read-only boot check\r\n"
            "ls [dir] List files\r\n"
            "cat file Text preview\r\n"
            "write file text   Save or replace text (alias save)\r\n"
            "reboot   Restart the computer\r\n"
            "poweroff Shut down\r\n"
            "identify Show a banner on the local display\r\n"
            "clear    Remove the banner\r\n"
            "exit     Close console\r\n"
            "");
        break;
    case NO_RESET:c->status=1;SAY("ACPI reset unavailable.\r\n");break;
    case POWER_OFF:SAY("Powering off.\r\n");break;
    case REBOOT:SAY("Restarting NativeOS.\r\n");break;
    case QUIT:SAY("Goodbye.\r\n");break;
    default:c->status=127;SAY("Unknown command. Type help.\r\n");
    }
    c->len=r->n;
    return DONE;
}
