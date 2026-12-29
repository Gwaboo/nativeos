// One second of read-only load. Keep both controllers occupied without
// exposing sectors or arbitrary device addresses to the remote console.
static void io_test_alarm(NativeTimer *t,uint64_t late){
    uint64_t now=t->due+late;
    timer_set(now,now+ticks_us(100),t);
}
static int io_test_report(Report *r){
    if(!clock_ready||nv.stage!=20||nv_io.lease.state!=DMA_FREE||!usb_disk[0]){
        SAY("Requires timer, idle NVMe and mounted /usb.\r\n");return 0;
    }
    // The host may disconnect. Do not retain pointers across a service turn.
    UINT8 ref[512],sector[512];
    if(!usb_blocks(0,0,1,ref)){SAY("USB reference read failed.\r\n");return 0;}
    unsigned good=0,echo=icmp_out,frames=desk.presents;
    UINT64 nv_start=nv_irqs,usb_start=usb_irqs,start=ordered_time();
    NativeTimer alarm={.fire=io_test_alarm};
    uint64_t lat[4]={0};
    irq_measure_start();
    timer_after_us(100,&alarm);
    int ok=1;
    do{
        // One live ticket from submission until verified retirement. Always
        // finish the NVMe request even when the USB branch disappears.
        UINT32 ticket=nv_begin(READ_SECTOR,nv.vol.disk.first,1,NULL);
        if(!ticket){ok=0;break;}
        int usb_ok=usb_blocks(0,0,1,sector);
        if(io_await(nv_step,&ticket,&nv,hz)!=IO_DONE||!usb_ok||
           u16le(nv.dma->data+510)!=0xaa55||!eq(ref,sector,sizeof ref)){
            ok=0;break;
        }
        good++;
        // Foreground work can issue new requests only after both retire.
        bench_yield();
    }while(tick_before(ticks(),start+hz)&&!session_ended);
    timer_cancel(&alarm);
    UINT64 elapsed=ordered_time()-start;
    irq_measure_finish(lat);
    SAY("Read-only NVMe + USB | verified pairs ");DEC(good);
    SAY(" | elapsed us ");DEC((elapsed/hz)*1000000+(elapsed%hz)*1000000/hz);ENDL();
    SAY("NVMe IRQs ");DEC(nv_irqs-nv_start);SAY(" | USB IRQs ");DEC(usb_irqs-usb_start);
    SAY(" | ping replies ");DEC(icmp_out-echo);SAY(" | presents ");DEC(desk.presents-frames);ENDL();
    SAY("Timer wake samples ");DEC(lat[0]);SAY(" | median ticks ");DEC(lat[1]);
    SAY(" | p99 ticks ");DEC(lat[2]);SAY(" | max ticks ");DEC(lat[3]);ENDL();
    if(!ok)SAY("Read failed or data changed.\r\n");
    return ok;
}
