// Only the synthetic NVMe VM uses a gate. All three requests are queued
// before the BSP masks its own interrupts and authorises actual submissions.
static uint32_t vm_reader_go;
static int vm_reader_gate(void *ctx,unsigned events,Engine *turn){
    NvReader *r=ctx;
    if(!owner_word(&vm_reader_go)){
        turn->delay=ticks_us(100);
        return IO_PENDING;
    }
    if(r->lease.state==DMA_FREE)events=OWNER_SUBMIT;
    return reader_step(ctx,events,turn);
}
static void vm_owner_check(void){
    uint64_t v[18];
    if(lab_dma(0,v)!=1||v[0]||v[1]!=15||v[2]||v[3]||lab_dma(13,v)!=0)
        stop("VM AP NVMe queue discovery");
    UINT64 mem=pages_get(16,0);
    if(!mem)stop("VM AP NVMe scratch");
    UINT8 *buf=(void *)(UINTN)mem;
    if(!lab_blocks(0,0,3*NV_READ_SECTORS,buf))stop("VM BSP reference");
    ReaderReply reply[3];
    for(unsigned i=0;i<3;i++){
        NvReader *r=nv_readers+i;
        if(r->hw.qid!=i+2||r->hw.ns!=nv.ns||r->hw.dma==(UINTN)nv.dma)
            stop("VM AP NVMe binding");
        r->owner.step=vm_reader_gate;
        if(!reader_post(i,i*NV_READ_SECTORS,NV_READ_SECTORS,reply+i)||
           reader_post(i,0,1,reply+i))stop("VM AP NVMe reservation");
    }
    if(lab_dma(2,v)!=-1||v[0]||v[3]!=14||nv_power_idle())stop("VM AP NVMe fence");
    UINT64 before=nv_irqs;
    __asm__ volatile("cli":::"memory");
    owner_publish(&vm_reader_go,1);
    UINT64 end=ordered_time()+hz;
    // VM-only negative control. No BSP ISR, ring service or engine turn.
    while((reader_busy(0)||reader_busy(1)||reader_busy(2))&&tick_before(ticks(),end))
        __asm__ volatile("pause");
    int ready=nv_irqs==before&&nv_workers_idle();
    __asm__ volatile("sti":::"memory");
    if(!ready)stop("VM AP completion depended on BSP");
    for(unsigned i=0;i<3;i++){
        NvReader *r=nv_readers+i;
        if(owner_word(reply[i].done)!=reply[i].ticket||r->result!=IO_DONE||
           !owner_word(speed_pages[i]+AP_QUEUE_IRQ/4)||r->reads!=1||r->pending||
           !eq(reader_data(r),buf+i*NV_GROUP_BYTES,NV_GROUP_BYTES))
            stop("VM AP NVMe DMA or local MSI-X");
        r->owner.step=reader_step;
    }
    // Repeated SQ and CQ phase wrap on parked cores. The buffer
    // size also forces a short PRP on every second workspace transfer.
    for(unsigned i=0;i<3;i++){
        if(lab_dma(2+i,v)!=1||v[0]!=1+i)stop("VM AP NVMe selection");
        for(unsigned j=0;j<11;j++){
            unsigned n=(j&1)?17:NV_READ_SECTORS;
            if(!lab_blocks(0,i*NV_READ_SECTORS,n,buf+3*NV_GROUP_BYTES)||
               !eq(buf+3*NV_GROUP_BYTES,buf+i*NV_GROUP_BYTES,n*512))
                stop("VM routed workspace read");
        }
        if(!lab_dma(0,v)||v[13+i]!=12||v[2]||v[3])stop("VM AP NVMe counters");
    }
    if(lab_dma(1,v)!=1||v[0]||!nv_power_idle()||!pages_put(mem))
        stop("VM AP restore BSP");
}
static UINT8 vm_routes[2][512];
static unsigned vm_route_done;
static void vm_client_read(void){
    unsigned i=executing==&remote_job;
    if(nv_selected_reader()!=i+1||!lab_blocks(0,0,1,vm_routes[i]))
        stop("VM per-client reader");
    vm_route_done|=1u<<i;
}
static void vm_client_check(void){
    uint64_t v[18];
    if(lab_dma(6,v)!=1||lab_dma(11,v)!=1||v[0]||v[16]!=1||v[17]!=2)
        stop("VM per-client assignment");
    uint64_t a=v[13],b=v[14];
    // Hold both devices until both foreground requests have parked.
    owner_publish(&vm_reader_go,0);
    for(unsigned i=0;i<2;i++)nv_readers[i].owner.step=vm_reader_gate;
    if(!task_start(&desktop_job,&desktop_job,vm_client_read)||
       !task_start(&remote_job,&remote_job,vm_client_read))stop("VM start client reads");
    Engine turn={ticks(),hz};
    io_advance(&turn);
    NvWait writer={0},same={.shared=1,.core=1};
    if(nv.reserved!=12||!desktop_job.wait||!remote_job.wait||
       nv_admit(&writer)!=IO_PENDING||nv_admit(&same)!=IO_PENDING||
       lab_dma(1,v)!=-1)stop("VM AP concurrent reservations");
    owner_publish(&vm_reader_go,1);
    UINT64 end=ticks()+hz;
    while(vm_route_done!=3&&tick_before(ticks(),end)){
        engine_dispatch();
        if(vm_route_done!=3)engine_wait(end,0);
    }
    if(vm_route_done!=3||!eq(vm_routes[0],vm_routes[1],512)||
       u16le(vm_routes[0]+510)!=0xaa55||lab_dma(1,v)!=1||
       v[0]||v[16]||v[17]||v[13]!=a+1||v[14]!=b+1||!nv_queue_idle())
        stop("VM concurrent results");
    for(unsigned i=0;i<2;i++)nv_readers[i].owner.step=reader_step;
}
