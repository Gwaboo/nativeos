#ifndef LAB_UI_TELEMETRY_H
#define LAB_UI_TELEMETRY_H
extern int volume_space(unsigned index,uint64_t *total,uint64_t *available);
static Panel panel;
static void desktop_draw(void);
static void desktop_tick(void);
static void ui_metrics(void);
static void desktop_start(void);
static int desktop_charts(void);
static void usb_panel(void);
static uint64_t chart_time,wait_ticks,busy_prev[4];
static unsigned refresh_status;
static void sample_load(NativeTimer *timer,uint64_t late){
    uint64_t now=timer->due+late,elapsed=now-chart_time;
    timer_set(now,now+ticks_ms(200),timer);
    chart_time=now;
    for(unsigned i=0;i<4;i++){
        uint64_t work=elapsed>wait_ticks?elapsed-wait_ticks:0;
        if(i){
            Worker w;
            if(worker_snapshot(i,&w)){
                work=w.busy-busy_prev[i];busy_prev[i]=w.busy;
                panel.job[i]=(uint8_t)w.active;
            }else{panel.job[i]=4;work=0;}
        }
        loads[i]=work>=elapsed?100:(unsigned)((work*100+elapsed/2)/elapsed);
        uint8_t *line=panel.trace[i];
        for(unsigned j=1;j<HISTORY;j++)line[j-1]=line[j];
        line[HISTORY-1]=loads[i];
    }
    for(unsigned j=1;j<HISTORY;j++)panel.ram[j-1]=panel.ram[j];
    panel.ram[HISTORY-1]=ram_in_use();panel.ram_free=available;
    if(panel.points<HISTORY)panel.points++;
    wait_ticks=0;
    if(desktop_charts())paint_charts=1;
}
static void ui_update(void){
    cpu_monitor_sample(&panel.mhz,&panel.temperature);
    usb_panel();
    ui_metrics();
    for(unsigned i=0;i<2;i++){
        if(!volume_space(i,&panel.total[i],&panel.available[i]))
            panel.total[i]=panel.available[i]=0;
    }
}
static void ui_first_frame(void){
    desktop_start();
    panel.ram[HISTORY-1]=ram_in_use();panel.ram_free=available;
    desktop_draw();
}
static void ui_network(NetPhase phase,unsigned mbps){
    unsigned ip=phase==NET_ONLINE?addr:0;
    if(panel.phase==phase&&panel.ip==ip&&panel.mbps==mbps)return;
    if(phase!=NET_ONLINE)panel.ssh=panel.identify=0;
    panel.phase=phase;panel.ip=ip;panel.mbps=mbps;
    desktop_draw();
}
static void sample_status(NativeTimer *timer,uint64_t late){
    // Publish refresh work to the desktop. Timer callbacks only set flags.
    uint64_t now=timer->due+late;
    refresh_status=1;
#ifdef NATIVE_OUTPUT
    gpu_detect_later();
#endif
    timer_set(now,now+hz,timer);
}
static void ui_begin(void){
    static NativeTimer chart={.fire=sample_load},stats={.fire=sample_status};
    chart_time=ticks();wait_ticks=0;
    for(unsigned i=1;i<4;i++){
        Worker w;
        if(worker_snapshot(i,&w)){busy_prev[i]=w.busy;panel.job[i]=w.active;}
        else panel.job[i]=4;
    }
    panel.ram[HISTORY-1]=ram_in_use();panel.ram_free=available;
    timer_set(chart_time,chart_time+ticks_ms(200),&chart);
    timer_set(chart_time,chart_time+hz,&stats);
    ui_update();
    desktop_draw();
}
#endif
