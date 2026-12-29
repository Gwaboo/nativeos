// Foreground bridge for startup, disconnect and final device shutdown.
// Independent device and client calls park inside their own task records.
static UINT64 *alternate_sp,*io_guard;
#ifdef NATIVE_VM_TEST
static UINT64 suspended_io;
#endif

static int suspend_owner(IoRequest *r){
    if(executing){
        task_yield(r);
        return r->result;
    }
    if(pending_io)stop("Recursive device request");
    pending_io=r;
#ifdef NATIVE_VM_TEST
    suspended_io++;
#endif
    io_switch(&alternate_sp);
    pending_io=NULL;
    return r->result;
}

static int io_service(Engine *e,void *owner,unsigned backlog){
    engine_progress(e,owner,backlog);
    // Anonymous register waits can own the audio codec. Radio operations
    // always identify their RX queue, including while waiting for ALIVE.
    if(owner&&!audio_busy()&&ha_active()){
        ha_progress(e->now);
        e->delay=ha_delay(e->now,e->delay);
    }
    if(wifi.scanning&&owner!=&wifi)radio_turn(e->now,0);
    if(io_work)io_advance(e);
    if(owner!=&wifi&&!wifi.deferred)e->delay=radio_window(e->now,e->delay);
    if(repeat_due){
        usb_repeats(e->now);
        engine_due(e,repeat_due);
    }
    // Desktop work uses cached state and never enters a second device
    // call. A full input batch keeps the engine runnable.
    uint64_t outer=draw_budget;
    draw_budget=0;
    if(trial.due)gpu_service();
    int runnable=desktop_progress()||usb_more;
    draw_budget=outer;
    return runnable||trial.due;
}
// A long stream of immediately ready requests can bypass parking entirely.
// Yield once per batch on the caller's stack, without waiting or resubmitting.
static void io_turn(void *owner){
    if(executing){task_yield(NULL);return;}
    Engine e={ticks(),0};
    unsigned backlog=usb_more;
    if(backlog)usb_more=0;
    timer_dispatch(e.now);
    io_service(&e,owner,backlog);
}
// Bounded checkpoints inside the filesystem and the verifier. Never
// reenter UI handlers, borrow a filesystem object or drive a control task.
void device_turn(void){
    if(executing){task_yield(NULL);return;}
    Engine e={ticks(),0};
    timer_dispatch(e.now);
    engine_progress(&e,NULL,usb_more);
}
// The desktop has released the filesystem stack between directory entries.
// Its cursor stays private. No controller ring is borrowed for this turn.
void directory_turn(void){io_turn(&desk);}
static void io_loop(void) __attribute__((noreturn));
static void io_loop(void){
    for(;;){
        IoRequest *r=pending_io;
        Engine e={ticks(),r->cap};
        unsigned backlog=usb_more;
        if(backlog)usb_more=0;
        int rc=io_resume(r,&e);
        // Even a completion on the first recheck must service a due timer.
        int fired=timer_dispatch(ticks());
        if(rc){
            if(backlog)usb_more=1;
            if(*io_guard!=IO_GUARD)stop("Event stack overflow");
            r->result=rc;
            io_switch(&alternate_sp);
            continue;
        }
        if(io_service(&e,r->owner,backlog)||fired)continue;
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
    io_checkpoint=io_turn;
}
