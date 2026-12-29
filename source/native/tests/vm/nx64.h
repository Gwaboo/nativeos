// Test faults and deadline expiry inside a disposable VM only. A clean run
// after each trap proves the next launch has fresh data and an intact host.
static unsigned vm_nx_fired;
static void vm_nx_alarm(NativeTimer *t,uint64_t late){
    (void)t;(void)late;
    if(nx_busy||!interrupts_enabled())stop("NX64 timer callback context");
    vm_nx_fired++;
}
static void vm_nx64(void){
    const unsigned char ok[]={0x31,0xc0,0x8c,0xc8,0xc3}; // return CS
    const unsigned char bad[]={0x0f,0x0b};
    const unsigned char fault[]={0x31,0xc0,0x8b,0x00,0xc3};
    const unsigned char spin[]={0xeb,0xfe};
    const unsigned char data[]={0xb8,0,0,0x42,0,0x8b,0x08,0xff,0x00,0x89,0xc8,0xc3};
    const unsigned char write_text[]={0xb8,0,0,0x40,0,0xff,0x00,0xc3};
    const unsigned char bad_stack[]={0x31,0xe4,0xc3};
    const unsigned char nonexec[]={0xb8,0,0,0x42,0,0xc6,0x00,0xc3,0xff,0xe0};
    uint64_t before=available;
    int value=-1;
    NativeTimer probe={.fire=vm_nx_alarm};
    if(!timer_after_ticks(0,&probe))stop("NX64 timer setup");
    if(!native_x64_run(ok,sizeof ok,0,&value))stop(nx_reason);
    if(vm_nx_fired!=1)stop("NX64 overdue timer");
    if(value!=35)stop("NX64 privilege");
    if(native_x64_run(ok,sizeof ok,sizeof ok,&value))stop("NX64 entry bounds");
#define NX_REJECT(program) do{ \
    if(native_x64_run(program,sizeof program,0,&value))stop("NX64 accepted " #program); \
    if(!native_x64_run(data,sizeof data,0,&value)||value||!interrupts_enabled()|| \
       before!=available||nx_busy)stop("NX64 failed recovery " #program); \
}while(0)
    NX_REJECT(bad);
    NX_REJECT(fault);
    NX_REJECT(write_text);
    NX_REJECT(nonexec);
    NX_REJECT(bad_stack);
    before=available;
    uint64_t irqs=clock_irqs;
    if(!timer_after_us(450,&probe))stop("NX64 preemption timer");
    if(native_x64_run(spin,sizeof spin,0,&value)||!same_text(nx_reason,"Execution time limit."))
        stop("NX64 execution budget");
    if(clock_irqs==irqs||vm_nx_fired!=2||before!=available)stop("NX64 missing preemption");
    if(!native_x64_run(ok,sizeof ok,0,&value)||value!=35)stop("NX64 timeout recovery");
#undef NX_REJECT
}
