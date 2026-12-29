// The caller retains its DMA buffers and filesystem state. Only the
// transport and independent event rings run here. Never start another
// request or detach a slot recursively while it is in use.
static unsigned io_dispatching;
static void service_io(void *owner,UINT64 deadline){
    if(io_dispatching)return;
    io_dispatching=1;
    int network=transport_step&&!rx_held&&!session_ended&&bar;
    if(network)transport_step(transport_arg);
    for(unsigned i=0;i<xhost_count;i++){
        XHost *hc=xhosts+i;
        if(hc==owner||hc->state!=X_RUNNING)continue;
        if((hc->events[hc->head][3]&1)==hc->cycle)xevent(hc,0,0,NULL,NULL);
    }
    UINT64 now=ticks();
    if((INT64)(deadline-now)>0)idle_window(now,deadline-now,network&&!session_ended);
    io_dispatching=0;
}

// Benchmarks do not hold any storage or device locks. Service the
// desktop too, outside timed work. Limit redraw checks to once per ms.
static void benchmark_turn(void){
    static UINT64 next;
    if(ticks()<next)return;
    next=ticks()+hz/1000;
    service_io(NULL,0);
    service_local();
}
