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
#include "platform/pci_scan.h"

static Panel panel;
static Canvas canvas;
static CpuTopology topology;
static void admit_ram(uint64_t address,uint64_t pages){
    if(!pages_add(address,pages))mb_fail("Bad RAM map");
}
static uint64_t epoch,hz;
static uint64_t cycles(void){
    uint32_t a,b;
    __asm__ volatile("rdtsc":"=a"(a),"=d"(b));
    return ((uint64_t)b<<32)|a;
}
#define LIFE_NOW() cycles()
#include "core/lifecycle.h"
static void ui_locks(unsigned);
void device_turn(void);
#include "ui/desktop/desktop.h"
#include "pc32.h"
#include "io32.h"
#include "drivers/nvme/storage.h"
#include "drivers/nvme/nv_irq.h"
#include "storage.h"
static unsigned long long ui_ms(void){return (cycles()-epoch)/(hz/1000);}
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
    arm(11932);epoch=cycles();
    while(!calibrated)__asm__ volatile("sti; hlt; cli":::"memory");
    hz=(cycles()-epoch)*100;
    if(hz<1000000)mb_fail("PIT calibration failed");
}
static void refresh_devices(void){file_devices[0]=drive_view(0);}
static int ui_media(void){return 1;}
static unsigned hw_pci_count(void){return device_count;}
static PciInfo hw_pci(unsigned i){
    Device *d=devices+i;
    XHost *hc=xhost_for(d);
    int disk=lab_enabled&&!live_mode&&d->key==nv.pci;
    return (PciInfo){.id=d->id,.address=d->key,.cls=d->class_rev>>8,.revision=d->class_rev&255,
        .msi=d->msi,.msix=d->msix,.driver=hc?"Native xHCI":disk?storage_name():"Unbound",
        .irq=hc?hc->mode:disk?nv_irq_mode:0,.ports=hc?hc->ports:0,
        .status=hc?(hc->state==X_RUNNING?DEVICE_RUNNING:DEVICE_STOPPED):disk?DEVICE_RUNNING:DEVICE_UNBOUND};
}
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
static void sound_action(unsigned action,unsigned input_id,unsigned value){
    (void)action;(void)input_id;(void)value;
}
static void wifi_load(int start){(void)start;}
static int ui_wifi_busy(void){return 0;}
static void ui_wifi_stop(void){}
static int ui_wifi_join(const char *name,const char *pass){(void)name;(void)pass;return 0;}
static const char *ui_wifi_status(void){return "No supported radio";}
static int ui_keys(char *out){*out=0;return 0;}
static int ui_diagnostic(unsigned code,unsigned char *out,unsigned cap){
    (void)code;
    char *start=(char *)out;
    return copy_text(start,cap,live_mode?"i686 Live   /   RAM workspace":"i686   /   Installed workspace")-start;
}
static const char *ui_power(int off){
    if(off)return "ACPI shutdown unavailable on i686.";
    if(ps_write(0x64,0xfe))for(;;)__asm__ volatile("cli; hlt");
    return "Reset unavailable.";
}
static void ui_metrics(void){
    panel.ram[HISTORY-1]=ram_in_use();panel.ram_free=available;
    panel.phase=NET_ABSENT;
    desk.up=ui_ms()/1000;
    PcTime t;
    if(rtc_sample(&t)){
        desk.time[0]='0'+t.hour/10;desk.time[1]='0'+t.hour%10;desk.time[2]=':';
        desk.time[3]='0'+t.minute/10;desk.time[4]='0'+t.minute%10;desk.time[5]=0;
    }else if(!desk.time[0])copy_text(desk.time,sizeof desk.time,"--:--");
    volume_space(0,panel.total,panel.available);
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
    mb_log("Desktop ready\n");
}
void multiboot_main(uint8_t *mb){
    mb_log("NativeOS i686\n");
    mb_parse(mb);
    acpi_root(info.root);
    mb_memory(admit_ram,1ULL<<32);
    boot_pages=((uintptr_t)image_end-0x200000+4095)/4096;
    if(info.wall)boot_pages+=1920*1080*4/4096;
    pc_input();
    start_clock();
    pci_discover();
    start_io();
    if(info.disk&&!clock_ready)mb_fail("Boot disk needs APIC and direct DMA");
    mb_storage();
    if(info.catalog_size&&info.catalog_size<=sizeof seed_data){
        memcpy(seed_data,info.catalog,info.catalog_size);
        seed_size=info.catalog_size;
    }
    canvas_init((uint32_t*)&canvas);
    if(info.wall){outputs.wall_w=1920;outputs.wall_h=1080;canvas_background(info.wall);}
    if(!task_start_pages(&desktop_job,&desktop_job,open_desktop,32))mb_fail("Desktop stack");
    uint64_t last=cycles(),idle=0;
    for(;;){
        unsigned sample=refresh;
        refresh=0;
        __asm__ volatile("sti":::"memory");
        if(sample&&ready_ui&&!desktop_job.run){
            uint64_t now=cycles(),elapsed=now-last;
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
        usb_service();
        if(io_work){
            Engine turn={ticks(),INT64_MAX};
            io_advance(&turn);
        }
        device_turn();
        if(ui_pending()||(sample&&ready_ui&&!desktop_job.run))
            task_start(&desktop_job,&desktop_job,desktop_tick);
        __asm__ volatile("cli":::"memory");
        if(refresh||ps_head!=ps_tail||ui_pending())continue;
        uint64_t start=cycles();
        uint64_t delay=usb_window(start,io_window(start,INT64_MAX),0);
        if(!delay)continue;
        if(delay<INT64_MAX){
            unsigned count=delay>=hz/20?59659:(delay*1193182+hz-1)/hz;
            arm(count<2?2:count);
        }
        __asm__ volatile("sti; hlt; cli":::"memory");
        idle_waits++;
        idle+=cycles()-start;
    }
}
