// Shared i686 interrupt and DMA setup for xHCI, AHCI and NVMe.
// Only identity-addressable MMIO and DMA32 pages can be handed to this CPU.
#include "platform/acpi_tables.h"
#include "core/memory/lines.h"
#include "core/timers/units.h"
static uint64_t ticks(void){return cycles();}
static uint64_t ticks_ms(unsigned ms){return ticks_for(hz,ms,1000);}
static uint64_t ticks_us(unsigned us){return ticks_for(hz,us,1000000);}
static void stop(const char *why){mb_fail(why);}
#include "core/io.h"
#include "core/task.h"
static int park32(IoRequest *r){
    if(!executing)return IO_FAILED;
    task_yield(r);
    return r->result;
}
static void zero(UINT8 *p,unsigned n){memset(p,0,n);}
static void cp(UINT8 *p,const UINT8 *q,unsigned n){memcpy(p,q,n);}
static void fence(void){dma_release();}
static int cache_mmio(UINT64 base,UINT64 bytes){
    if(!mb_map_range(base,bytes))return 0;
    for(unsigned i=0;i<used_ranges;i++)
        if(base<ranges[i].end*4096&&base+bytes>ranges[i].first*4096)return 0;
    return 1;
}
static int cache_dma(const void *p,UINT64 n,int strict){
    return !strict&&dma_span32(p,n);
}
#include "core/memory/dma_pages.h"
#include "platform/mmio.h"
#include "core/interrupts/device_irq.h"
typedef struct {unsigned line;} IntxSource;
static int clock_ready;
#include "core/interrupts/routes.h"
#include "drivers/usb/xhci.h"
#include "drivers/usb/bind.h"
#include "ui/adapters/usb_inventory.h"

static void start_io(void){
    unsigned a,b,c,d;
    __cpuid(1,a,b,c,d);
    // Until the i686 mapper supports DMA remapping, leave those controllers untouched.
    if(boot_acpi!=1||boot_iommu||!(d&512)||!(d&32))return;
    __asm__ volatile("rdmsr":"=a"(a),"=d"(d):"c"(0x1b));
    if(d||(a&0xc00)!=0x800)return;
    local_apic=(void *)(a&~4095u);
    if(!local_apic)return;
    local_apic[0xf0/4]=0x100|VECTOR_SPURIOUS;
    local_apic[0x80/4]=0;
    clock_ready=1;
    io_park=park32;
    usb_online();
}
