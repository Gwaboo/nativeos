#ifndef LAB_DASHBOARD_H
#define LAB_DASHBOARD_H
extern int volume_space(unsigned index,uint64_t *total,uint64_t *available);
static Panel panel;
static uint64_t chart_time,wait_ticks,busy_prev[4];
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
    if(panel.points<HISTORY)panel.points++;
    wait_ticks=0;
    panel_draw(&panel);
}
static uint64_t frequency_time,frequency_count;
static int sample_clock;
static void dashboard_update(void){
    if(sample_clock){
        uint64_t t=ordered_time(),c=cpu_counter(0xe8);
        uint64_t delta=c-frequency_count,dt=t-frequency_time;
        // Use the preceding poll interval. Never busy-wait for a display sample.
        if(dt && dt<=hz*10 && delta<50000000000ULL){
            panel.mhz=(unsigned)((delta*((hz+500)/1000)/dt+500)/1000);
        }else panel.mhz=0;
        frequency_count=c;frequency_time=t;
    }
    uint64_t v[12]={0};
    uint8_t brand[48]={0};
    panel.temperature=0;
    if(lab_telemetry(1,v,brand)&&(v[1]&(1u<<31))){
        unsigned margin=(v[1]>>16)&127;
        if(margin<v[0])panel.temperature=v[0]-margin;
    }
    for(unsigned i=0;i<2;i++){
        if(!volume_space(i,&panel.total[i],&panel.available[i]))
            panel.total[i]=panel.available[i]=0;
    }
    panel_draw(&panel);
}
static void dashboard_begin(void){
    panel_valid=0;
    panel=(Panel){0};
    chart_time=ticks();wait_ticks=0;
    for(unsigned i=1;i<4;i++){
        Worker w;
        if(worker_snapshot(i,&w)){busy_prev[i]=w.busy;panel.job[i]=w.active;}
        else panel.job[i]=4;
    }
    panel.online=1;panel.ip=addr;
    UINT8 link=R8(0x6c);
    panel.mbps=link&16?1000:(link&8?100:10);
    sample_clock=dell_skylake(cpu_leaf(0,0),cpu_leaf(1,0)) && (cpu_leaf(6,0).c&1);
    if(sample_clock){frequency_time=ordered_time();frequency_count=cpu_counter(0xe8);}
    waitms(10);
    dashboard_update();
}
#endif
