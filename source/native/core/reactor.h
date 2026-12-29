// Single core-0 dispatcher for pending I/O. Enter only for a real wait.
// The foreground keeps its original stack, including any pinned SSH future.
// No allocation, copying, repeated submission or nested device dispatch.
#include "continuation.h"
static UINT64 *alternate_sp,*io_guard;
static IoRequest *pending_io;
#ifdef NATIVE_VM_TEST
static UINT64 suspended_io;
#endif

static int suspend_owner(IoRequest *r){
    if(pending_io)stop("Recursive device request");
    pending_io=r;
#ifdef NATIVE_VM_TEST
    suspended_io++;
#endif
    io_switch(&alternate_sp);
    pending_io=NULL;
    return r->result;
}

static void io_loop(void) __attribute__((noreturn));
static void io_loop(void){
    for(;;){
        IoRequest *r=pending_io;
        Engine e={ticks(),r->cap};
        unsigned backlog=usb_more;
        if(backlog)usb_more=0;
        int rc=io_resume(r,&e);
        // Even a completion on the first recheck must service a due timer.
        int fired=timer_dispatch(e.now);
        if(rc){
            if(backlog)usb_more=1;
            if(*io_guard!=IO_GUARD)stop("Event stack overflow");
            r->result=rc;
            io_switch(&alternate_sp);
            continue;
        }
        if(!clock_ready&&!timers.head){
            // Startup before the APIC delivery test cannot use HLT.
            __asm__ volatile("pause");
            continue;
        }
        engine_progress(r->owner,backlog);
        // A known owner allows independent DMA progress. A radio command
        // always retains its RX queue, including while waiting for ALIVE.
        if(r->owner){
            if(ha_active()){
                ha_progress(e.now);
                e.delay=ha_delay(e.now,e.delay);
            }
            if(wifi.scanning&&r->owner!=&wifi&&!wifi.deferred){
                wifi_drain(e.now,0);
                if(!wifi.deferred)e.delay=wifi_delay(e.now,e.delay);
            }
        }
        if(fired||usb_more)continue;
        if(usb_polling&&e.delay>ticks_ms(1))e.delay=ticks_ms(1);
        e.delay=timer_delay(e.now,e.delay);
        engine_idle(e.now,e.delay,transport_ready());
    }
}
static void io_start(void){
    io_guard=(UINT64 *)(UINTN)pages_get(IO_STACK_PAGES,0);
    if(!io_guard)stop("Event stack allocation failed");
    alternate_sp=io_frame(io_guard,io_loop);
    io_park=suspend_owner;
}
