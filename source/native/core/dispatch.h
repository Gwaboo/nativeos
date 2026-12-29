// Driver bindings for the boot CPU. Direct calls keep this table-free.
static int engine_dispatch(void){
    // A wake-only timer has no callback to rearm it. Give its owner
    // this turn before starting a frame. Idle may be skipped on RX,
    // so only a fresh wake can defer service, never the sleep latch.
    if(timer_dispatch(ticks())==TIMER_WOKE)return 1;
    audio_service();wifi_service();usb_service();
    if(refresh_status){
        refresh_status=paint_charts=0;
        ui_update();
        desk.dirty=1;
    }else if(paint_charts){
        paint_charts=0;
        desk.dirty=1;
    }
    desktop_tick();
    // A timer may have interrupted a device turn or a frame. The owner
    // will rearm or cancel its own deadline when the executor resumes it.
    return timers.head==&command_wake&&!tick_before(ticks(),command_wake.due);
}
static UINT64 engine_delay(UINT64 now,UINT64 until,UINT64 lease_due){
    if(timers.woke){timers.woke=0;return 0;}
    if(painting||desk.head!=desk.tail||refresh_status||paint_charts)return 0;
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
    if(!delay)return;
    if(network){
        delay=ether_delay(start,delay);
        // A latched status bit may need acknowledgement even when the last
        // RX descriptor has already returned to hardware.
        if(!delay){transport_due=0;return;}
    }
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
static inline UINT64 tcp_retry(UINT64 us){
    // A runnable socket with no TX credit cannot make progress by spinning.
    if(tx_blocked&&(!us||us>100))return 100;
    return us;
}
void lab_wait(uint64_t tcp_us){
    tcp_us=tcp_retry(tcp_us);
    if(!tcp_us)return;
    UINT64 now=ticks(),tcp=now+ticks_us(tcp_us<1000000?tcp_us:1000000);
    UINT64 delay=engine_delay(now,tcp,lease_due);
    engine_idle(now,delay,1);
}
uint32_t lab_irqs(uint64_t *v){
    v[0]=clock_ready?(tsc_mode?2:1):0;v[1]=hz;v[2]=clock_irqs;
    for(unsigned i=0;i<3;i++)v[3+i]=speed_ready?speed_pages[i][AP_TIMER_COUNT/4]:0;
    v[6]=ether_irqs;v[7]=other_irqs;v[8]=irq_stage;
    v[9]=naps;v[10]=nap_ticks/(hz/1000);v[11]=empty_waits;v[12]=usb_irqs;
    v[13]=clock_ready&&interrupts_enabled();v[14]=foreground_irqs;
    v[15]=timers.fired;v[16]=timers.last_late;v[17]=timers.worst_late;v[18]=worker_irqs;
    // Resolve only for a report. No addresses or timer references cross the ABI.
    if(!worst_callback)return 0;
    if(worst_callback==sample_load)return 1;
    if(worst_callback==sample_status)return 2;
    if(worst_callback==io_test_alarm)return 3;
    return 4;
}

// No service below starts a second control transaction. The suspended
// caller retains the filesystem, any open host transfer and its live stack.
static int transport_ready(void){
    return transport_step&&!rx_held&&!session_ended&&bar;
}
static unsigned io_dispatching;
// A pending command can borrow TCP processing, never the SSH future.
// Keep the first requested wake across unrelated device interrupts.
static void transport_progress(Engine *e){
    UINT64 irq=ether_irqs;
    if(!transport_due||!tick_before(e->now,transport_due)||irq!=transport_irq||
       (tx_blocked?!(ring->t[wr].flags&OWN):!(ring->r[rd].flags&OWN))){
        transport_irq=irq;
        UINT64 us=tcp_retry(transport_step(transport_arg));
        if(!msi_live&&us>100)us=100;
        UINT64 delay=ticks_us(us);
        transport_due=e->now+delay;
        if(delay<e->delay)e->delay=delay;
    }else engine_due(e,transport_due);
}
static void engine_progress(Engine *e,void *owner,unsigned backlog){
    if(io_dispatching)return;
    io_dispatching=1;
    if(transport_ready())transport_progress(e);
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
    Engine e={now,0};
    engine_progress(&e,NULL,usb_more);
    engine_dispatch();
}
