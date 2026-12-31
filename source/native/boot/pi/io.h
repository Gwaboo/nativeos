// Adapt NativeOS's shared I/O tasks and xHCI driver to the Pi bridge and GIC.
typedef uint8_t UINT8;
typedef uint16_t UINT16;
typedef uint32_t UINT32;
typedef uint64_t UINT64;
typedef uintptr_t UINTN;
typedef int64_t INT64;
#include "core/memory/pages.h"
#include "core/memory/lines.h"
#include "core/timers/units.h"
#include "platform/pci_device.h"
static inline UINT64 ticks(void){return pi_ticks();}
static inline UINT64 ticks_ms(UINT64 n){return ticks_for(hz,n,1000);}
static inline UINT64 ticks_us(UINT64 n){return ticks_for(hz,n,1000000);}
static void stop(const char *why){
    pi_log(why);
    for(;;)__asm__ volatile("wfi");
}
#include "core/io.h"
#include "core/task.h"
void *native_pages(unsigned n){return (void *)pages_get(n,0);}
void native_release(void *p){pages_put((uintptr_t)p);}
static int pi_park(IoRequest *r){
    if(!executing)return IO_FAILED;
    task_yield(r);
    return r->result;
}
#include "network/wire.h"
static uint32_t mm32(volatile uint8_t *p,unsigned off){return *(volatile uint32_t *)(p+off);}
static void fence(void){dma_release();}
static void *dma_pages(unsigned key,unsigned n){
    (void)key;return (void *)pages_get(n,1);
}
typedef struct {unsigned line;} IntxSource;
static Device devices[1];
static unsigned device_count;
static volatile UINT64 usb_irqs;
#include "filesystem/disk.h"
#include "drivers/gpu/pointer.h"
static volatile uint32_t *iman;
static volatile unsigned wake;
static volatile uint8_t *mapped(Device *d,unsigned index,unsigned bytes){
    return !index&&bytes<=d->length[0]?(volatile uint8_t *)pi_host.mmio:NULL;
}
static unsigned pci_read(unsigned key,unsigned off){
    return key==pi_host.key?*(volatile uint32_t *)(pi_host.cfg+off):~0u;
}
static void pci_write16(unsigned key,unsigned off,unsigned value){
    if(key==pi_host.key&&off==4)*(volatile uint32_t *)(pi_host.cfg+off)=value&65535;
}
enum {VECTOR_USB=1};
static unsigned irq_prepare(Device *d,unsigned vector,unsigned n,IntxSource *pin,
        volatile UINT64 *count,volatile uint32_t *pending,volatile uint32_t *ack){
    if(d!=devices||vector!=VECTOR_USB||n!=1||count!=&usb_irqs||pending!=ack)return 0;
    iman=ack;pin->line=pi_host.irq;
    return !!pin->line;
}
static int irq_arm(Device *d,unsigned *mode,unsigned n,IntxSource *pin){
    if(!*mode||n!=1||pin->line!=pi_host.irq||!pi_intx(1))return 0;
    pci_write16(d->key,4,pci_read(d->key,4)&~0x400u);
    return !(pci_read(d->key,4)&0x400);
}
static int irq_stop(Device *d,unsigned *mode,IntxSource *pin){
    (void)pin;
    pci_write16(d->key,4,pci_read(d->key,4)|0x400);
    *mode=0;
    return pi_intx(0);
}
void pi_xirq(void){
    if(iman&&(*iman&1)){*iman=3;usb_irqs++;wake=1;}
}
#define NATIVE_NO_USB_AUDIO
#include "drivers/usb/xhci.h"
#include "drivers/usb/bind.h"

static void pi_io_start(void){
    if(!pages_add(IO_BASE,IO_PAGES))return;
    if(!pi_host.cfg)return;
    if(!task_prepare(&desktop_job,32))return;
    devices[0]=(Device){.key=pi_host.key,.id=pi_host.id,.class_rev=0x0c033000,.length={pi_host.bytes}};
    device_count=1;io_park=pi_park;
    usb_online();
}
static void pi_io_step(void){
    if(!xhost_count)return;
    wake=0;
    usb_service();
    if(io_work){
        Engine turn={ticks(),INT64_MAX};
        io_advance(&turn);
    }
    PiDevice *d=pi_device+pi_host.index;
    if(!d->driver&&xhosts[0].state==X_RUNNING){
        d->driver="xHCI";pi_log("xHCI online\n");
    }
}
uint64_t pi_io_deadline(uint64_t deadline){
    if(!xhost_count)return deadline;
    uint64_t now=ticks();
    if(wake||deadline<=now)return 0;
    uint64_t delay=usb_window(now,io_window(now,deadline-now),0);
    return delay?now+delay:0;
}
