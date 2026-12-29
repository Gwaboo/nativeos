// The desktop and the authenticated file/command owner have independent
// stacks. The SSH executor stays on its original stack and can poll peers.
static IoTask remote_job;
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

static void power_service(void){
    // Existing owners may still have outstanding DMA or a queued write.
    // Stop accepting topology changes and drain them before the reset.
    usb_closing=1;
    usb_service();
    if(desktop_job.run||remote_job.run||!radio_idle(NULL)||audio_busy()||!usb_idle())return;
    unsigned request=power_pending;
    power_pending=0;
    if(!ws_all_idle()||!nv_queue_idle()){
        usb_closing=0;
        power_prompt(request);
        power_dialog.error="Storage busy. Power action cancelled.";
        desk.dirty=1;
        return;
    }
    power_action(request==2);
    if(desk.showing)usb_closing=0;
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
    if(desktop_needs_io()&&
       task_start_pages(&desktop_job,&desktop_job,desktop_tick,32))return;
    desktop_tick();
}
