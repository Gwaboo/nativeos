// Driver bindings for the boot CPU. Direct calls keep this table-free.
static void engine_dispatch(void){
    timer_dispatch(ticks());
    audio_service();wifi_service();usb_service();
    if(refresh_status){
        refresh_status=paint_charts=0;
        ui_update();
    }else if(paint_charts){
        paint_charts=0;
        desk.dirty=1;
    }
    desktop_tick();
}
static UINT64 engine_delay(UINT64 now,UINT64 until,UINT64 lease_due){
    if(refresh_status||paint_charts)return 0;
    if(timers.woke){timers.woke=0;return 0;}
    Engine e={now,timer_delay(now,hz)};
    engine_due(&e,until);
    engine_due(&e,lease_due);
    e.delay=usb_delay(now,e.delay);
    e.delay=audio_delay(now,e.delay);
    return wifi_delay(now,e.delay);
}
// Only the final readiness check belongs here. The IRQ latch covers
// delivery between a device check and the atomic STI/HLT pair.
static void engine_idle(UINT64 start,UINT64 delay,int network){
    if(network)delay=ether_delay(delay);
    if(!delay)return;
    if(!clock_ready){
        __asm__ volatile("pause");
        wait_ticks+=ticks()-start;empty_waits++;return;
    }
    if(clock_sleep(start,delay)){
        UINT64 elapsed=ticks()-start;
        nap_ticks+=elapsed;wait_ticks+=elapsed;naps++;
    }
}
static void engine_wait(UINT64 until,int network){
    UINT64 now=ticks();
    engine_idle(now,engine_delay(now,until,0),network);
}
void lab_wait(uint64_t tcp_us){
    if(!tcp_us)return;
    UINT64 now=ticks(),tcp=now+ticks_us(tcp_us<1000000?tcp_us:1000000);
    UINT64 delay=engine_delay(now,tcp,lease_start+hz*(lease/2));
    engine_idle(now,delay,1);
}
void lab_irqs(uint64_t *v){
    v[0]=clock_ready?(tsc_mode?2:1):0;v[1]=hz;v[2]=clock_irqs;
    if(speed_ready)for(unsigned i=0;i<3;i++)v[3+i]=speed_pages[i][AP_TIMER_COUNT/4];
    v[6]=ether_irqs;v[7]=other_irqs;v[8]=irq_stage;
    v[9]=naps;v[10]=nap_ticks/(hz/1000);v[11]=empty_waits;v[12]=usb_irqs;
    v[13]=clock_ready&&interrupts_enabled();v[14]=foreground_irqs;
    v[15]=timers.fired;v[16]=timers.last_late;v[17]=timers.worst_late;v[18]=worker_irqs;
}

// No service below starts a second control transaction. The suspended
// caller retains the filesystem, any open host transfer and its live stack.
static int transport_ready(void){
    return transport_step&&!rx_held&&!session_ended&&bar;
}
static unsigned io_dispatching;
static void engine_progress(void *owner,unsigned backlog){
    if(io_dispatching)return;
    io_dispatching=1;
    if(transport_ready())transport_step(transport_arg);
    // An IRQ is shared by all controllers. Sleeping hardware needs no ring
    // walk on unrelated network, timer or storage interrupts.
    static UINT64 seen;
    UINT64 irq=usb_irqs;
    if(xhost_count&&(irq!=seen||backlog||usb_polling)){
        seen=irq;
        usb_progress(owner);
    }
    io_dispatching=0;
}

#include "reactor.h"

// Benchmarks do not hold any storage or device locks. Service the
// desktop too, outside timed work. Limit redraw checks to once per ms.
static void benchmark_turn(void){
    static UINT64 next;
    UINT64 now=ticks();
    if(next&&tick_before(now,next))return;
    next=now+ticks_ms(1);
    engine_progress(NULL,usb_more);
    engine_dispatch();
}
