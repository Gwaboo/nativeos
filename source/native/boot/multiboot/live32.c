// i686. The foreground owns the filesystem and UI. No native
// x86-64 modules or host ABI are linked into this image.
#include <string.h>
#include <cpuid.h>
#include "info.h"
#include "core/memory/pages.h"
#include "drivers/gpu/pointer.h"
#include "core/interrupts/vectors.h"
#include "ui/panel.h"
#include "drivers/wifi/networks.h"
#include "drivers/usb/keys.h"
#include "filesystem/ram.h"
typedef uint8_t UINT8;
typedef uint16_t UINT16;
typedef uint32_t UINT32;
typedef uint64_t UINT64;
typedef uintptr_t UINTN;
typedef int64_t INT64;
#include "network/wire.h"
#include "platform/pci_scan.h"

static Panel panel;
static Canvas canvas;
static CpuTopology topology;
static void admit_ram(uint64_t address,uint64_t pages){
    if(!pages_add(address,pages))mb_fail("Bad RAM map");
}
static uint64_t epoch;
#include "core/timers/tsc.h"
#include "core/timers/ordered.h"
#include "core/timers/timer.h"
#include "core/timers/epoch.h"
// The PIT is rearmed once at the end of each foreground turn.
static void timer_rearm(void){}
#define LIFE_NOW() ticks()
#include "core/lifecycle.h"
static void ui_locks(unsigned);
void device_turn(void);
#include "ui/desktop/desktop.h"
#include "pc32.h"
#include "io32.h"
#include "platform/power.h"
#include "ui/adapters/usb.h"
void *native_pages(unsigned n){return (void*)(UINTN)pages_get(n,0);}
void native_release(void *p){pages_put((UINTN)p);}
#include "drivers/nvme/storage.h"
#include "drivers/nvme/nv_irq.h"
#include "storage.h"
static unsigned long long ui_ms(void){return (ticks()-epoch)/(hz/1000);}
void device_turn(void){ps_service();}
void directory_turn(void){device_turn();}
static void arm(unsigned count){
    out8(0x43,0x30);
    out8(0x40,count);out8(0x40,count>>8);
}
static void start_clock(void){
    unsigned a,b,c,d;
    __cpuid(1,a,b,c,d);
    if(!(d&16))mb_fail("Missing TSC");
    topology_add(&topology,(CpuLocation){.apic=b>>24});
    if(__get_cpuid_max(0x80000000,NULL)>=0x80000004){
        unsigned id[12];
        for(unsigned i=0;i<3;i++){
            unsigned *v=id+i*4;
            __cpuid(0x80000002+i,v[0],v[1],v[2],v[3]);
        }
        memcpy(hardware.processor,id,48);
    }
    // Use one PIT interrupt to calibrate uptime on CPUs without CPUID.15H.
    arm(11932);epoch=ticks();
    while(!calibrated)__asm__ volatile("sti; hlt; cli":::"memory");
    hz=(ticks()-epoch)*100;
    if(hz<1000000)mb_fail("PIT calibration failed");
}
#include "drivers/bind.h"
#include "ui/adapters/hardware.h"
static const CpuTopology *hw_topology(void){return &topology;}
static unsigned hw_load(unsigned i){return i?0:panel.trace[0][HISTORY-1];}
static unsigned ui_display_revision(void){return 1;}
static unsigned ui_monitors(UiMonitor *out){
    *out=(UiMonitor){.width=screen.width,.height=screen.height,.primary=1,.active=1,.id=1,.name="Boot framebuffer"};
    return 1;
}
static int ui_primary_rect(Damage *out){*out=(Damage){0,0,screen.width,screen.height};return 1;}
static int ui_arrange(const UiMonitor *out,unsigned count){return count==1&&out->primary;}
static void ui_detect(void){display_sync();}
static unsigned ui_modes(unsigned id,UiMode *out,unsigned *current){
    *out=(UiMode){screen.width,screen.height,0};*current=0;return id==1;
}
static unsigned ui_mode_trial(void){return 0;}
static int ui_try_mode(unsigned id,unsigned c,unsigned rev){(void)id;(void)c;(void)rev;return 0;}
static int ui_confirm_mode(int keep){(void)keep;return 0;}
static int ui_frequency(unsigned target){(void)target;return 0;}
static void save_sound(void){ /* i686 preferences last for this session. */ }
#include "ui/adapters/wifi.h"
static int ui_keys(char *out){*out=0;return 0;}
static int ui_diagnostic(unsigned code,unsigned char *out,unsigned cap){
    (void)code;
    char *start=(char *)out;
    return copy_text(start,cap,live_mode?"i686 Live   /   RAM workspace":"i686   /   Installed workspace")-start;
}
static const char *ui_power(int off){
    if(off&&!pm_control[0])return "ACPI shutdown unavailable.";
    if(!usb_flush_all())return "USB storage is busy.";
    if(!ether_irq_stop())return "Ethernet shutdown unconfirmed.";
    power_pending=1;
    drivers_quiesce();
    if(off){acpi_power_off();return "Shutdown failed.";}
    if(restart_port)acpi_restart();
    if(ps_write(0x64,0xfe))for(;;)__asm__ volatile("cli; hlt");
    return "Reset unavailable.";
}
static void ui_metrics(void){
    panel.ram[HISTORY-1]=ram_in_use();panel.ram_free=available;
    desk.up=ui_ms()/1000;
    PcTime t;
    if(rtc_sample(&t)){
        desk.time[0]='0'+t.hour/10;desk.time[1]='0'+t.hour%10;desk.time[2]=':';
        desk.time[3]='0'+t.minute/10;desk.time[4]='0'+t.minute%10;desk.time[5]=0;
    }else if(!desk.time[0])copy_text(desk.time,sizeof desk.time,"--:--");
    volume_space(0,panel.total,panel.available);
}
// The i686 desktop handles ARP and ICMP without a TCP service.
static void online_service(void){
    UINT8 *packet;
    int n=wired_receive(&packet,0);
    if(n>0)wired_reply(packet,n);
}
static void online_end(void){quiet_until=phy_due=lease_due=0;}
#include "network/dhcp.h"
static WiredService net;
static IoTask phy_job;
static void start_link(void){
    wired_start(&net);
    while(net.starting){
        UINT64 due=wired_step(&net),now=ticks();
        if(net.starting&&tick_before(now,due))io_delay(due-now);
    }
}
static unsigned ready_ui;
static int ui_pending(void){
    return ready_ui&&!desktop_job.run&&(desk.head!=desk.tail||desk.dirty||painting||desk.requested);
}
static void open_desktop(void){
    storage_start();
    if(!lab_enabled)mb_fail("Workspace unavailable");
    places_start();
    desktop_start();
    desktop_draw();
    ready_ui=1;
    if(virt.common)wired_start(&net);
    else if(nic_key&&!task_start(&phy_job,&phy_job,start_link))mb_fail("Ethernet stack");
    mb_log("Desktop ready\n");
}
void multiboot_main(uint8_t *mb){
    mb_log("NativeOS i686\n");
    mb_parse(mb);
    acpi_root(info.root);
    acpi_power_prepare();
    mb_memory(admit_ram,1ULL<<32);
    boot_pages=((uintptr_t)image_end-0x200000+4095)/4096;
    if(info.wall)boot_pages+=1920*1080*4/4096;
    pc_input();
    start_clock();
    PcTime date;
    if(rtc_sample(&date))wall_seed_fields(date.year,date.month,date.day,date.hour,date.minute,date.second,ticks());
    panel.phase=NET_ABSENT;
    network_epoch=ticks();
    pci_discover();
    start_io();
    if(info.disk&&!clock_ready)mb_fail("Boot disk needs APIC and direct DMA");
    mb_storage();
    if(clock_ready){drivers_probe();drivers_attach();}
    if(info.catalog_size&&info.catalog_size<=sizeof seed_data){
        memcpy(seed_data,info.catalog,info.catalog_size);
        seed_size=info.catalog_size;
    }
    canvas_init((uint32_t*)&canvas);
    if(info.wall){outputs.wall_w=1920;outputs.wall_h=1080;canvas_background(info.wall);}
    if(!task_start_pages(&desktop_job,&desktop_job,open_desktop,32))mb_fail("Desktop stack");
    uint64_t last=ticks(),idle=0;
    for(;;){
        unsigned sample=refresh;
        refresh=0;
        __asm__ volatile("sti":::"memory");
        if(sample&&ready_ui&&!desktop_job.run){
            uint64_t now=ticks(),elapsed=now-last;
            unsigned load=elapsed>idle?100-(idle*100/elapsed):0;
            last=now;idle=0;
            for(unsigned j=1;j<HISTORY;j++){
                panel.trace[0][j-1]=panel.trace[0][j];
                panel.ram[j-1]=panel.ram[j];
            }
            panel.trace[0][HISTORY-1]=load;
            if(panel.points<HISTORY)panel.points++;
            char previous=desk.time[4];
            ui_metrics();
            int charts=desktop_charts();
            if(charts)task_sample(now);
            if(charts||desk.time[4]!=previous||shown(APP_SETTINGS))desk.dirty=1;
        }
        if(sample)mouse_rates(ticks());
        if(timers.head)timer_dispatch(ticks());
        usb_service();
        audio_service();
        if(wifi.scanning||radio_cancel)radio_turn(ticks(),1);
        if(io_work){
            Engine turn={ticks(),INT64_MAX};
            io_advance(&turn);
        }
        int online=ready_ui&&nic_key&&!phy_job.run;
        uint64_t due=online?wired_step(&net):0;
        device_turn();
        if(ui_pending()||(sample&&ready_ui&&!desktop_job.run))
            task_start(&desktop_job,&desktop_job,desktop_tick);
        __asm__ volatile("cli":::"memory");
        if(refresh||ps_head!=ps_tail||ui_pending())continue;
        uint64_t start=ticks();
        uint64_t delay=audio_delay(start,usb_window(start,io_window(start,timer_delay(start,INT64_MAX)),0));
        delay=radio_window(start,delay);
        if(due)delay=remaining(start,delay,due);
        if(online)delay=ether_delay(start,delay);
        if(!delay)continue;
        if(delay<INT64_MAX){
            unsigned count=delay>=hz/20?59659:(delay*1193182+hz-1)/hz;
            arm(count<2?2:count);
        }
        __asm__ volatile("sti; hlt; cli":::"memory");
        idle_waits++;
        idle+=ticks()-start;
    }
}
