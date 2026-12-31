// Single foreground core. A board supplies its input sources, clock and
// interrupt mask. Shared code owns desktop work, sampling and deadlines.
static CpuTopology topology;
static const CpuTopology *hw_topology(void){return &topology;}
static unsigned hw_load(unsigned i){return i?0:panel.trace[0][HISTORY-1];}
static int ui_frequency(unsigned target){(void)target;return 0;}
static int ui_keys(char *out){*out=0;return 0;}
void *native_pages(unsigned n){return (void *)(UINTN)pages_get(n,0);}
void native_release(void *p){pages_put((UINTN)p);}
void directory_turn(void){device_turn();}
static unsigned ready_ui;
static int ui_pending(void){
    return ready_ui&&!desktop_job.run&&(desk.head!=desk.tail||desk.dirty||painting||desk.requested);
}
static void foreground_sample(uint64_t *last,uint64_t *idle){
    uint64_t now=ticks(),elapsed=now-*last;
    unsigned load=elapsed>*idle?100-(*idle*100/elapsed):0;
    *last=now;*idle=0;
    for(unsigned j=1;j<HISTORY;j++){
        panel.trace[0][j-1]=panel.trace[0][j];
        panel.ram[j-1]=panel.ram[j];
    }
    panel.trace[0][HISTORY-1]=load;
    if(panel.points<HISTORY)panel.points++;
    mouse_rates(now);
    char previous=desk.time[4];
    ui_metrics();
    int charts=desktop_charts();
    if(charts)task_sample(now);
    if(charts||desk.time[4]!=previous||shown(APP_SETTINGS))desk.dirty=1;
}
static inline void foreground_events(void){
    if(timers.head)timer_dispatch(ticks());
    usb_service();
}
static inline void foreground_io(void){
    if(io_work){
        Engine turn={ticks(),INT64_MAX};
        io_advance(&turn);
    }
}
static inline void foreground_desktop(int sample){
    if(ui_pending()||(sample&&ready_ui&&!desktop_job.run))
        task_start(&desktop_job,&desktop_job,desktop_tick);
}
static inline uint64_t foreground_delay(uint64_t now,uint64_t limit){
    return usb_window(now,io_window(now,timer_delay(now,limit)),0);
}
