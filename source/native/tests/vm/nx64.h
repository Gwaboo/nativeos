// NX64 applications run as trusted ring-0 kernel code. Check privilege, fresh
// per-launch state, the fixed output mailbox and page cleanup. Faults and
// loops are no longer contained, so the VM does not execute them here.
static void vm_nx64(void){
    for(unsigned i=0;i<used_ranges;i++)
        for(unsigned j=0;j<sizeof nx_slots/sizeof *nx_slots;j++)
            if(ranges[i].first<nx_slots[j].end&&ranges[i].end>nx_slots[j].first)
                stop("NX64 RAM overlap");
    const unsigned char cpl[]={0x8c,0xc8,0x83,0xe0,0x03,0xc3}; // return CS & 3
    const unsigned char data[]={0xb8,0,0,0x42,0,0x8b,0x08,0xff,0x00,0x89,0xc8,0xc3};
    const unsigned char text[]={0xb8,0xd0,0xff,0x42,0,0xc6,0x00,'H',
                                0xc6,0x40,0x01,'i',0xc6,0x40,0x02,0,0x31,0xc0,0xc3};
    uint64_t before=available;
    int value=-1;
    if(!native_x64_run(cpl,sizeof cpl,0,&value))stop(nx_reason);
    if(value)stop("NX64 privilege");
    if(!interrupts_enabled()||nx_busy)stop("NX64 state");
    if(native_x64_run(cpl,sizeof cpl,sizeof cpl,&value))stop("NX64 entry bounds");
    for(unsigned i=0;i<2;i++){
        if(!native_x64_run(data,sizeof data,0,&value)||value||nx_busy)stop("NX64 fresh data");
        if(!interrupts_enabled())stop("NX64 interrupts");
    }
    if(!native_x64_run(text,sizeof text,0,&value)||value||!same_text(nx_output,"Hi"))
        stop("NX64 output mailbox");
    if(available!=before)stop("NX64 page leak");
}
