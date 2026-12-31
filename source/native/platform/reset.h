// The Dell lab build retains its own firmware reset path.
extern void ws_disable(void);
#ifdef NATIVE_MULTIBOOT
#include "power.h"
static void reset_prepare(void){acpi_power_prepare();}
int lab_can_reboot(void){return restart_port!=0;}
static int can_shutdown(void){return pm_control[0]!=0;}
#else
static int can_shutdown(void){return RT&&RT->ResetSystem;}
static UINT8 reset_value;
static void reset_prepare(void){
    const UINT8 *f=boot_fadt;
    reset_value=0;
    if(f&&u32le(f+4)>=129&&(u32le(f+112)&(1u<<10))&&
       f[116]==1&&f[117]==8&&!f[118]&&f[119]==1&&
       u64le(f+120)==0xb2&&f[128]==0x73)reset_value=f[128];
}
int lab_can_reboot(void){return reset_value!=0;}
#endif
// The first accepted request owns the transition. Once the desktop closes,
// every subsequent phase keeps new requests fenced, including on failure.
enum { POWER_CLOSING=1,POWER_POSTED,POWER_WAITING,POWER_EXPIRED,POWER_FAILED };
static unsigned power_pending,power_active;
static UINT64 power_deadline;
static int power_request(unsigned request){
    if(power_pending||!request||request>2)return 0;
    if(request==1?!lab_can_reboot():!can_shutdown())return 0;
    power_deadline=ticks()+10*hz;
    power_pending=request;
    return 1;
}
void lab_reboot(void){power_request(1);}
void lab_poweroff(void){power_request(2);}

// After shutdown notification the controller must never accept more I/O.
// A missing controller or an unconfirmed shutdown is a terminal error.
static int power_storage(void){
#ifdef NATIVE_PORTABLE
    if(ahci.selected)return ahci_shutdown();
#endif
    if(nv.stage!=20)return 1;
    UINT32 cc=reg_get(0x14);
    if(cc==~0u||!(cc&1)||(cc&(3u<<14)))return 0;
    reg_set(0x14,cc|(1u<<14));
    return io_register((void *)(UINTN)(nv.mmio+0x1c),4,14,8,5*hz,ticks_ms(1));
}
static void power_timeout(NativeTimer *timer,uint64_t late){
    (void)timer;(void)late;
    if(power_active==POWER_WAITING)power_active=POWER_EXPIRED;
}
static NativeTimer power_response={.fire=power_timeout};
static int power_runnable(void){
    return power_active==POWER_POSTED||power_active==POWER_EXPIRED;
}
static void power_failed(const char *message){
    power_active=POWER_FAILED;
    note(message);
}
#ifdef NATIVE_VM_TEST
static unsigned vm_handoffs;
#endif
// Foreground only. The closing task has already returned and been unlinked.
// Consume the post before touching hardware. A returning reset is terminal.
static void power_handoff(void){
    if(power_active!=POWER_POSTED||desktop_job.run||executing||io_granted||pending_io)return;
    power_active=POWER_WAITING;
#ifdef NATIVE_VM_TEST
    // Simulate a delayed response without invoking either platform service.
    if(desktop_job.wait||desktop_job.work.result!=IO_DONE||timers.dispatching)
        stop("VM power task still owns handoff");
    vm_handoffs++;
#else
    ring_cancel();
    if(power_pending==2){
        note("Powering off");
#ifdef NATIVE_MULTIBOOT
        acpi_power_off();
#else
        if(RT&&RT->ResetSystem){
            int irq=firmware_enter();
            RT->ResetSystem(EfiResetShutdown,EFI_SUCCESS,0,NULL);
            firmware_leave(irq);
        }
#endif
        power_failed("Shutdown failed. Power cycle.");
        return;
    }
    if(power_pending!=1||!lab_can_reboot()){
        power_failed("Reset unavailable. Power cycle.");
        return;
    }
    note("Restarting   /   ACPI reset");
#ifdef NATIVE_MULTIBOOT
    acpi_restart();
#else
    __asm__ volatile("outb %0,%w1"::"a"(reset_value),"d"(0xb2):"memory");
#endif
#endif
    if(!timer_after_ms(500,&power_response))power_failed("Reset failed. Power cycle.");
}
