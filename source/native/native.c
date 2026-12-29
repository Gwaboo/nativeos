// Native composition and post-UEFI startup. Drivers are linked into one image.
#include <efi.h>
#include <efilib.h>
#include "network/wire.h"
#include "../display/gop.h"
#include "core/engine.h"
#include "core/timers/tsc.h"
#include "core/io.h"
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
#include "core/memory/pages.h"
#include "core/cpu/telemetry.h"
#include "core/memory/cache.h"
#include "drivers/ethernet/controller.h"
#include "drivers/nvme/storage.h"
#include "platform/discover.h"
#include "platform/pci.h"
#include "platform/reset.h"
#include "boot/bootvars.h"
#include "core/cpu/cores.h"
#include "ui/adapters/telemetry.h"
#include "boot/provision.h"
#include "services/console.h"
#include "core/interrupts/device_irq.h"
#include "drivers/nvme/nv_irq.h"
#include "platform/platform.h"
#include "drivers/audio/hda.h"
#include "drivers/wifi/iwl8265.h"
#include "filesystem/ntfs/native.h"
#include "drivers/usb/xhci.h"
#include "drivers/audio/router.h"
#include "ui/adapters/usb.h"
#include "ui/adapters/native.h"
#include "boot/display_cache.h"
#include "services/board.h"
#include "core/dispatch.h"
#include "network/dhcp.h"
#ifdef NATIVE_VM_TEST
#include "tests/vm/boot.h"
#endif
static void run(void) __attribute__((noreturn));
static void run(void){
    simd_setup(&boot_simd);
    copy_select(boot_simd.verified);
    network_epoch=ticks();
    wifi_probe();
    audio_probe();
    ui_first_frame();
    storage_start();
    turbo_state=start_turbo(platform_power_allowed(nv.stage,nv.id));
    cpu_monitor_start();
    // Early handoff and calibration precede the first verified timer wake.
    io_step=engine_progress;
#ifdef NATIVE_VM_TEST
    speed_init(1);
    if(!naps)stop("VM AP timer wake");
#else
    speed_init(0);
#endif
    nvme_events();
    places_start();
    ui_begin();
    bench_turn=benchmark_turn;
#ifdef NATIVE_VM_TEST
    vm_check();
#endif
    network_loop();
}
#include "boot/entry.h"
