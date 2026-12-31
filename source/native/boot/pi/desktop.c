// The shell owns the foreground. Board callbacks only enqueue input.
#include <string.h>
#include "ui/panel.h"
#include "drivers/wifi/networks.h"
#include "filesystem/ram.h"
#include "board.h"
static Panel panel;
static Canvas canvas;
static void desktop_key(unsigned,unsigned);
static void ui_locks(unsigned bits);
void device_turn(void);
#include "drivers/usb/keys.h"
#define LIFE_NOW() pi_ticks()
#include "core/lifecycle.h"
#include "ui/desktop/desktop.h"
#include "ui/adapters/framebuffer.h"
#include "io.h"
static CpuTopology topology;
static const CpuTopology *hw_topology(void){return &topology;}
static unsigned hw_load(unsigned i){return i?0:panel.trace[0][HISTORY-1];}
static unsigned hw_pci_count(void){return pi_count;}
static PciInfo hw_pci(unsigned i){
    if(i>=pi_count)return (PciInfo){0};
    PiDevice *p=pi_device+i;
    return (PciInfo){.address=i,.id=p->id,.cls=p->cls,.driver=p->driver,.irq=p->irq,
        .status=p->driver?DEVICE_DETECTED:DEVICE_UNBOUND};
}
#include "ui/adapters/usb.h"
#include "ui/adapters/usb_inventory.h"
static unsigned hw_usb_count(void){return xhci_count()+(pi_hid.role!=0);}
static UsbInfo hw_usb(unsigned i){
    if(!pi_hid.role||i){
        UsbInfo u=xhci_device(i-(pi_hid.role!=0));
        u.controller=pi_host.index;
        return u;
    }
    return (UsbInfo){.controller=pi_controller,.port=1,.vid=pi_hid.vendor,.pid=pi_hid.product,
        .cls=3,.protocol=pi_hid.role,.ready=1,.speed=pi_hid.speed,
        .interval_us=pi_hid.interval,.boot=pi_hid.role};
}
static int ui_keys(char *out){*out=0;return 0;}
static int ui_diagnostic(unsigned code,unsigned char *buf,unsigned cap){
    (void)code;
    return copy_text((char *)buf,cap,model_name)-(char *)buf;
}
void pi_network(unsigned phase,uint32_t ip,unsigned mbps){
    if(panel.phase==phase&&panel.ip==ip&&panel.mbps==mbps)return;
    panel.phase=phase;panel.ip=ip;panel.mbps=mbps;desk.dirty=1;
}
static int ui_frequency(unsigned target){(void)target;return 0;}
static void wifi_load(int start){(void)start;}
static int ui_wifi_busy(void){return 0;}
static void ui_wifi_stop(void){}
static int ui_wifi_join(const char *name,const char *pass){(void)name;(void)pass;return 0;}
static const char *ui_wifi_status(void){return "No supported radio";}
static void sound_action(unsigned action,unsigned input,unsigned value){
    (void)action;(void)input;(void)value;
}
static unsigned long long ui_ms(void){return pi_ms();}
static const char *ui_power(int off){
    if(!ws_all_idle()||!usb_idle())return "Storage busy";
    if(!usb_flush_all())return "Storage flush failed";
    usb_quiesce();
    return pi_power(off);
}
static void ui_metrics(void){
    extern char __stack[];
    panel.ram[HISTORY-1]=((uintptr_t)__stack+4095)/4096+managed-available;
    panel.ram_free=available;
    panel.temperature=pi_temperature();
    desk.up=ui_ms()/1000;
    unsigned m=desk.up/60,h=m/60%24;
    desk.time[0]='0'+h/10;desk.time[1]='0'+h%10;desk.time[2]=':';
    desk.time[3]='0'+m%60/10;desk.time[4]='0'+m%10;desk.time[5]=0;
    volume_space(0,panel.total,panel.available);
}
static BootKeyboard keyboard;
void pi_hid_changed(void){usb_revision++;}
void pi_keys(const unsigned char report[8]){
    keyboard_report(&keyboard,report,ui_ms(),1000);
}
void pi_pointer(int x,int y,int buttons,int wheel){
    panel.pointer=1;panel.buttons=buttons;
    panel.mx=clamp_value(panel.mx+x,0,screen.width-1);
    panel.my=clamp_value(panel.my+y,0,screen.height-1);
    desktop_mouse(panel.mx,panel.my,buttons,wheel);
}
void pi_key(unsigned key,unsigned mods){desktop_key(key,mods);}
void device_turn(void){pi_events();}
void directory_turn(void){device_turn();}
static uint8_t ram[LIVE_SECTORS*512] __attribute__((aligned(4096)));
static int persistent;
int portable_live(void){return persistent?0:LIVE_DIRECT;}
unsigned portable_seed(const uint8_t **out){*out=NULL;return 0;}
unsigned workspace_sector_size(void){return 512;}
int lab_blocks(int wr,uint32_t s,unsigned n,uint8_t *b){return persistent?pi_blocks(wr,s,n,b):live_blocks(wr,s,n,b);}
int esp_blocks(int wr,uint32_t s,unsigned n,uint8_t *b){(void)wr;(void)s;(void)n;(void)b;return 0;}
extern int ws_mount(void);
void pi_desktop(const PiBoard *board){
    screen=board->display;
    copy_text(model_name,sizeof model_name,"Raspberry Pi 4 Model B");
    copy_text(manufacturer,sizeof manufacturer,"Raspberry Pi");
    copy_text(hardware.processor,sizeof hardware.processor,"Arm Cortex-A72");
    hardware.installed=board->ram;
    hardware.mapping="Direct";
    for(unsigned i=0;i<board->cores&&i<CPU_LIMIT;i++){
        topology_add(&topology,(CpuLocation){.core=i,.apic=i});
        if(i)panel.job[i]=4;
    }
    panel.phase=NET_ABSENT;
    persistent=pi_volume();
    if(persistent&&!ws_mount())persistent=0;
    if(persistent)pi_log("SD workspace ready\n");
    else{
        live_ram=ram;live_format(ram);
        pi_log(ws_mount()?"RAM workspace ready\n":"Workspace unavailable\n");
    }
    canvas_init((uint32_t *)&canvas);
    places_start();
    desktop_start();
    pi_io_start();
    desktop_draw();
    pi_log(panel_valid?"Desktop ready\n":"Display unavailable\n");
    uint64_t last=pi_ticks(),idle=0;
    for(;;){
        uint64_t now=pi_ticks();
        int sample=now/hz!=last/hz&&!desktop_job.run;
        if(sample){
            uint64_t span=now-last;
            for(unsigned j=1;j<HISTORY;j++){
                panel.trace[0][j-1]=panel.trace[0][j];
                panel.ram[j-1]=panel.ram[j];
            }
            panel.trace[0][HISTORY-1]=idle<span?100-idle*100/span:0;
            if(panel.points<HISTORY)panel.points++;
            last=now;idle=0;
            task_sample(now);
            char minute=desk.time[4];
            ui_metrics();
            if(minute!=desk.time[4]||desktop_charts()||shown(APP_SETTINGS))desk.dirty=1;
        }
        device_turn();
        pi_io_step();
        keyboard_tick(&keyboard,ui_ms(),1000);
        if(!xhost_count)desktop_tick();
        else if(!desktop_job.run&&(sample||painting||desk.dirty||desk.head!=desk.tail||desk.requested)){
            if(!task_start_pages(&desktop_job,&desktop_job,desktop_tick,32))stop("No desktop stack");
            continue;
        }
        idle+=pi_wait(keyboard.due);
    }
}
