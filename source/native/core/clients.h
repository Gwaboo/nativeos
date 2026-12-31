// The desktop and the authenticated file/command owner have independent
// stacks. The SSH executor stays on its original stack and can poll peers.
static struct {
    void (*call)(void *);
    void *arg;
    unsigned ready;
} remote_call;
static void run_remote(void){
    remote_call.call(remote_call.arg);
    remote_call.call=NULL;
    remote_call.arg=NULL;
    remote_call.ready=1;
}
void lab_async(void (*call)(void *),void *arg){
    if(remote_job.run||remote_call.ready)stop("Overlapping command owners");
    remote_call.call=call;
    remote_call.arg=arg;
    // Stack space is acquired only once, on first use. On a machine
    // without sufficient RAM, retain the ordinary foreground bridge.
    if(!task_start_pages(&remote_job,&remote_job,run_remote,32))run_remote();
}
int lab_async_busy(void){return remote_job.run!=NULL;}
int lab_async_done(void){
    if(!remote_call.ready)return 0;
    remote_call.ready=0;
    return 1;
}
static int remote_join(void *ctx,Engine *e){
    (void)ctx;(void)e;
    return remote_job.run?IO_PENDING:IO_DONE;
}
void lab_async_drain(void){
    // Disconnect may cancel a Rust future while a transfer still owns
    // its buffer. Complete the request before releasing the Rust frame.
    if(remote_job.run&&io_await(remote_join,NULL,NULL,INT64_MAX)!=IO_DONE)
        stop("Command drain failed");
    remote_call.ready=0;
}

static void power_cancel(const char *reason){
    power_prompt(power_pending);
    power_dialog.error=reason;
    desk.dirty=1;
    usb_closing=power_pending=power_active=0;
}
// Borrow the idle desktop stack for the driver drain only. The foreground
// takes over once task_step has returned and io_advance has unlinked us.
static void power_action(void){
    if(!usb_flush_all()){
        power_cancel("USB flush failed. Power action cancelled.");
        return;
    }
    desktop_quiesce();
    radio_stop();
    audio_quiesce();
    usb_quiesce();
    lab_enabled=esp_enabled=0;
    ws_disable();
    note("Closing storage");
    if(!power_storage()||!storage_irq_stop()){
        power_failed("Storage shutdown unconfirmed. Reset cancelled.");
        return;
    }
    if(!ether_irq_stop()){
        power_failed("Ethernet IRQ shutdown unconfirmed. Reset cancelled.");
        return;
    }
    power_active=POWER_POSTED;
}
static void power_service(void){
    if(power_active&&power_active!=POWER_CLOSING){
        if(power_active==POWER_POSTED)power_handoff();
        else if(power_active==POWER_EXPIRED)power_failed("Reset timed out. Power cycle.");
        return;
    }
    // Drain completions even when topology changes and new opens are fenced.
    usb_closing=1;
    usb_service();
    if(power_active)return;
    if(desktop_job.run||remote_job.run||remote_call.ready||
       !radio_idle(NULL)||audio_busy()||!usb_idle()){
        if(!tick_before(ticks(),power_deadline))
            power_cancel("Device busy. Power action cancelled.");
        return;
    }
    if(pending_settings.power_error){
        pending_settings.power_error=0;
        power_cancel("Settings save failed. Power action cancelled.");
        return;
    }
    if(!nv_workers_idle()&&tick_before(ticks(),power_deadline)&&nv_review_workers(power_deadline))return;
    if(!ws_all_idle()||!nv_power_idle()){
        power_cancel("Storage busy. Power action cancelled.");
        return;
    }
    if(!module_shutdown()){
        power_cancel("Driver service busy. Power action cancelled.");
        return;
    }
    if(!task_start_pages(&desktop_job,&desktop_job,power_action,32)){
        power_cancel("Power task unavailable. Try again.");
        return;
    }
    elapsed_quiesce();
    sandbox_stop();
    power_active=POWER_CLOSING;
}

static inline int desktop_needs_io(void){
    if(desk.head!=desk.tail||desk.requested)return 1;
    if(sound.listening&&(foreground()!=APP_SETTINGS||desk.section!=SEC_SOUND))return 1;
    unsigned rev=ws_revision(0);
    return !folder.ready||rev!=folder.revision||(*pad.path&&rev!=pad.revision)||
           browser.media!=(unsigned)ui_media();
}
static inline void desktop_service(void){
    if(desktop_job.run){desktop_progress();return;}
    if(painting){desktop_resume();return;}
    if(web_state==WEB_READY&&!store_busy&&ws_idle()){
        if(task_start_pages(&desktop_job,&desktop_job,web_commit,32))return;
        web_state=WEB_IDLE;
        web_info("Update cancelled. Insufficient RAM to verify the catalogue.");
    }
    if(desktop_needs_io()&&
       task_start_pages(&desktop_job,&desktop_job,desktop_tick,32))return;
    desktop_tick();
}
