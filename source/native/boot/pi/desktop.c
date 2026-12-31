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
#define USB_WORKSPACE
static int is_workspace(unsigned);
static int claim_workspace(unsigned);
static void lost_workspace(unsigned);
#include "io.h"
static unsigned hw_pci_count(void){return pi_count;}
static PciInfo hw_pci(unsigned i){
    if(i>=pi_count)return (PciInfo){0};
    PiDevice *p=pi_device+i;
    return (PciInfo){.address=i,.id=p->id,.cls=p->cls,.driver=p->driver,.irq=p->irq,
        .status=p->driver?DEVICE_DETECTED:DEVICE_UNBOUND};
}
#include "ui/adapters/foreground.h"
#include "ui/adapters/usb.h"
#include "ui/adapters/usb_inventory.h"
static unsigned hw_usb_count(void){return xhci_count()+(pi_hid.role!=0);}
static UsbInfo hw_usb(unsigned i){
    if(!pi_hid.role||i)return xhci_device(i-(pi_hid.role!=0));
    return (UsbInfo){.controller=pi_controller,.port=1,.vid=pi_hid.vendor,.pid=pi_hid.product,
        .cls=3,.protocol=pi_hid.role,.ready=1,.speed=pi_hid.speed,
        .interval_us=pi_hid.interval,.boot=pi_hid.role};
}
static int ui_diagnostic(unsigned code,unsigned char *buf,unsigned cap){
    (void)code;
    return copy_text((char *)buf,cap,model_name)-(char *)buf;
}
void pi_network(unsigned phase,uint32_t ip,unsigned mbps){
    if(panel.phase==phase&&panel.ip==ip&&panel.mbps==mbps)return;
    panel.phase=phase;panel.ip=ip;panel.mbps=mbps;desk.dirty=1;
}
static void wifi_load(int start){(void)start;}
static int ui_wifi_busy(void){return 0;}
static void ui_wifi_stop(void){}
static int ui_wifi_join(const char *name,const char *pass){(void)name;(void)pass;return 0;}
static const char *ui_wifi_status(void){return "No supported radio";}
static unsigned long long ui_ms(void){return pi_ms();}
static const char *ui_power(int off){
    if(!ws_all_idle()||!usb_idle())return "Storage busy";
    if(!usb_flush_all())return "Storage flush failed";
    audio_quiesce();
    usb_quiesce();
    return pi_power(off);
}
static void ui_metrics(void){
    panel.ram[HISTORY-1]=ram_in_use();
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
    keyboard_report(&keyboard,report,ticks(),hz);
}
void pi_pointer(int x,int y,int buttons,int wheel){
    panel.pointer=1;panel.buttons=buttons;
    panel.mx=clamp_value(panel.mx+x,0,screen.width-1);
    panel.my=clamp_value(panel.my+y,0,screen.height-1);
    desktop_mouse(panel.mx,panel.my,buttons,wheel);
}
void pi_key(unsigned key,unsigned mods){desktop_key(key,mods);}
void device_turn(void){pi_events();}
static uint8_t ram[LIVE_SECTORS*512] __attribute__((aligned(4096)));
#include "drivers/sd/sdhci.h"
#include "workspace.h"
static const PiBoard *boot_board;
static void start_storage(void){open_workspace(boot_board);}
static unsigned refresh;
static void sample_due(NativeTimer *timer,uint64_t late){
    uint64_t now=timer->due+late;
    refresh=1;
    timer_set(now,now+hz-late%hz,timer);
}
uint64_t pi_io_deadline(void){
    if(wake||ui_pending())return 0;
    uint64_t now=ticks();
    uint64_t delay=foreground_delay(now,remaining(now,INT64_MAX,keyboard.due));
    delay=audio_delay(now,delay);
    return delay?now+delay:0;
}
static void start_ui(void){
    canvas_init((uint32_t *)&canvas);
    places_start();
    desktop_start();
    desktop_draw();
    pi_log(panel_valid?"Desktop ready\n":"Display unavailable\n");
    ready_ui=1;
}
void pi_desktop(const PiBoard *board){
    screen=board->display;
    copy_text(model_name,sizeof model_name,"Raspberry Pi 4 Model B");
    copy_text(manufacturer,sizeof manufacturer,"Raspberry Pi");
    copy_text(hardware.processor,sizeof hardware.processor,"Arm Cortex-A72");
    extern char __stack[];
    boot_pages=((uintptr_t)__stack+4095)/4096;
    hardware.installed=board->ram;
    hardware.mapping="Direct";
    for(unsigned i=0;i<board->cores&&i<CPU_LIMIT;i++){
        topology_add(&topology,(CpuLocation){.core=i,.apic=i});
        if(i)panel.job[i]=4;
    }
    panel.phase=NET_ABSENT;
    sound.status="No USB audio device";
    pi_io_start();
    boot_board=board;
    if(!task_start(&desktop_job,&desktop_job,start_storage))stop("Storage startup failed");
    static NativeTimer sample_timer={.fire=sample_due};
    uint64_t last=ticks(),idle=0;
    timer_set(last,last+hz,&sample_timer);
    for(;;){
        wake=0;
        foreground_events();
        if(refresh&&ready_ui&&!desktop_job.run)foreground_sample(&last,&idle);
        audio_service();
        foreground_io();
        pi_io_step();
        if(!ready_ui&&!desktop_job.run){
            if(wanted&&!persistent&&ticks()>=expire){
                wanted=NULL;
                pi_log("USB workspace unavailable, using RAM\n");
                open_workspace(&(PiBoard){0});
            }
            if(!wanted)task_start(&desktop_job,&desktop_job,start_ui);
        }
        device_turn();
        if(keyboard.due)keyboard_tick(&keyboard,ticks(),hz);
        foreground_desktop(refresh);
        refresh=0;
        idle+=pi_wait();
    }
}
