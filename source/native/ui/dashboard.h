#ifndef LAB_DASHBOARD_H
#define LAB_DASHBOARD_H
extern int volume_space(unsigned index,uint64_t *total,uint64_t *available);
static Panel panel;
static void desktop_draw(void);
static void desktop_tick(void);
static void ui_metrics(void);
static void desktop_start(void);
static int desktop_charts(void);
static void usb_panel(void);
static uint64_t paint,chart_time,wait_ticks,busy_prev[4];
static void sample_load(void){
    uint64_t now=ticks(),elapsed=now-chart_time;
    if(elapsed<hz/5)return;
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
    if(desktop_charts())desktop_draw();
}
static ActiveClock previous_clock;
static uint32_t clock_ref;
static void dashboard_update(void){
    if(clock_ref){
        ActiveClock now=active_sample();
        panel.mhz=active_mhz(previous_clock,now,clock_ref);
        previous_clock=now;
    }
    uint64_t v[12]={0};
    uint8_t brand[48]={0};
    panel.temperature=0;
    if(lab_telemetry(1,v,brand)&&(v[1]&(1u<<31))){
        unsigned margin=(v[1]>>16)&127;
        if(margin<v[0])panel.temperature=v[0]-margin;
    }
    usb_panel();
    ui_metrics();
    for(unsigned i=0;i<2;i++){
        if(!volume_space(i,&panel.total[i],&panel.available[i]))
            panel.total[i]=panel.available[i]=0;
    }
    desktop_draw();
}
static void dashboard_first_frame(void){
    desktop_start();
    panel.ram[HISTORY-1]=ram_in_use();panel.ram_free=available;
    desktop_draw();
}
static void dashboard_network(NetPhase phase,unsigned mbps){
    unsigned ip=phase==NET_ONLINE?addr:0;
    if(panel.phase==phase&&panel.ip==ip&&panel.mbps==mbps)return;
    if(phase!=NET_ONLINE)panel.ssh=panel.identify=0;
    panel.phase=phase;panel.ip=ip;panel.mbps=mbps;
    desktop_draw();
}
static void dashboard_tick(void){
    sample_load();
    if(ticks()-paint>=hz){dashboard_update();paint=ticks();}
}
static void dashboard_begin(void){
    chart_time=ticks();wait_ticks=0;
    for(unsigned i=1;i<4;i++){
        Worker w;
        if(worker_snapshot(i,&w)){busy_prev[i]=w.busy;panel.job[i]=w.active;}
        else panel.job[i]=4;
    }
    panel.ram[HISTORY-1]=ram_in_use();panel.ram_free=available;
    paint=chart_time;
    CpuId vendor=cpu_leaf(0,0);
    clock_ref=0;
    if(dell_skylake(vendor,cpu_leaf(1,0))&&vendor.a>=6&&(cpu_leaf(6,0).c&1)){
        clock_ref=reference_mhz(vendor.a>=0x16?cpu_leaf(0x16,0).a&65535:0);
        previous_clock=active_sample();
        waitms(10); // Initial reading only. Updates never wake the CPU to measure.
    }
    dashboard_update();
}
#endif
