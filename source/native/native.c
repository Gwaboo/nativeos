// Native composition and post-UEFI startup. Drivers are linked into one image.
#include <efi.h>
#include <efilib.h>
#include "network/wire.h"
#include "../display/gop.h"
#include "core/timers/tsc.h"
#include "ui/panel.h"

static void stop(const char *why) __attribute__((noreturn));
static void stop(const char *why){
#ifdef NATIVE_VM_TEST
    for(const char *a=why;*a;a++)__asm__ volatile("outb %0,$0xe9"::"a"(*a));
#endif
    note(why);
    for(;;)__asm__ volatile("cli; hlt");
}
static void fence(void){__asm__ volatile("mfence":::"memory");}
#include "drivers/ethernet/controller.h"
#include "drivers/nvme/storage.h"
#include "core/pages.h"
#include "platform/discover.h"
#include "platform/pci.h"
#include "platform/reset.h"
#include "boot/bootvars.h"
#include "core/cpu/telemetry.h"
#include "core/cpu/cores.h"
#include "ui/dashboard.h"
#include "boot/provision.h"
#include "services/console.h"
#include "core/interrupts/device_irq.h"
#include "drivers/nvme/nv_irq.h"
#include "platform/platform.h"
#include "filesystem/ntfs/native.h"
#include "drivers/usb/xhci.h"
#include "ui/usb.h"
#include "ui/desktop/native.h"
#include "services/board.h"
#include "network/dhcp.h"
#ifdef NATIVE_VM_TEST
#include "tests/vm.h"
#endif
static void run(void) __attribute__((noreturn));
static void run(void){
    network_epoch=ticks();
    dashboard_first_frame();
    storage_start();
    turbo_state=start_turbo(platform_power_allowed(nv.stage,nv.id));
#ifdef NATIVE_VM_TEST
    speed_init(1);
#else
    speed_init(0);
#endif
    nvme_events();
    dashboard_begin();
#ifdef NATIVE_VM_TEST
    vm_check();
#endif
    network_loop();
}
#include "boot/entry.h"
