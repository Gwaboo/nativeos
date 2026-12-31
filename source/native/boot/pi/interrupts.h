// GICv2. Interrupts capture input, the foreground dispatches it to the UI.
static volatile unsigned head,tail,sd_events;
static uint8_t serial_input[128];
static void enable(unsigned id){
    if(id)write32(hw.gic+0x100+(id/32)*4,1u<<(id%32));
}
static void interrupts_start(void){
    if(!hw.gic||!hw.cpu)return;
    write32(hw.gic,1);
    write32(hw.cpu+4,255);write32(hw.cpu,1);
    enable(30);
    if(hw.uart&&hw.uart_irq){
        *(volatile uint8_t *)(hw.gic+0x800+hw.uart_irq)=1;
        enable(hw.uart_irq);
        write32(hw.uart+0x38,0x50);
    }
    __asm__ volatile("dsb sy; msr daifclr,#2; isb":::"memory");
}
int pi_intx(int on){
    unsigned id=pi_host.irq;
    if(!id||!hw.gic||!hw.cpu)return 0;
    if(on){
        *(volatile uint8_t *)(hw.gic+0x800+id)=1;
        enable(id);
    }else write32(hw.gic+0x180+(id/32)*4,1u<<(id%32));
    return 1;
}
void pi_irq(void){
    unsigned ack=read32(hw.cpu+12),id=ack&1023;
    if(id>=1020)return;
    if(id==30)__asm__ volatile("msr cntp_ctl_el0,xzr; isb":::"memory");
    else if(id==pi_host.irq)pi_xirq();
    else if(id==hw.genet_irq)genet_irq();
    else if(id==hw.usb_irq)usb_irq();
    else if(id==hw.sd_irq){
        uint32_t flags=read32(hw.sd+0x30);
        write32(hw.sd+0x30,flags);
        sd_events|=flags;
    }
    else if(id==hw.uart_irq){
        for(unsigned n=0;n<32&&!(read32(hw.uart+0x18)&16);n++){
            unsigned c=read32(hw.uart),next=(tail+1)%sizeof serial_input;
            if(next!=head){serial_input[tail]=c;tail=next;}
        }
        write32(hw.uart+0x44,0x50);
    }
    __asm__ volatile("dsb sy":::"memory");
    write32(hw.cpu+16,ack);
}
uint64_t pi_wait(uint64_t due){
    if(!hw.gic||!hw.cpu)return 0;
    uint64_t idle=0;
    uint64_t now=pi_ms(),next=(now/1000+1)*1000;
    if(due&&due<next)next=due;
    uint64_t deadline=start+(next*hz+999)/1000;
    __asm__ volatile("msr daifset,#2":::"memory");
    if(usb.due&&usb.due<deadline)deadline=usb.due;
    if(net.due&&net.due<deadline)deadline=net.due;
    uint64_t io=pi_io_deadline(deadline-start);
    if(io&&head==tail&&!usb.event&&!net.event){
        deadline=start+io;
        uint64_t before=counter();
        __asm__ volatile("msr cntp_cval_el0,%0; msr cntp_ctl_el0,%1; isb; wfi"
            ::"r"(deadline),"r"(1UL):"memory");
        idle=counter()-before;
    }
    __asm__ volatile("msr daifclr,#2; isb":::"memory");
    return idle;
}
void pi_events(void){
    genet_step();
    usb_step();
    for(unsigned i=0;head!=tail&&i<8;i++){
        unsigned c=serial_input[head];head=(head+1)%sizeof serial_input;
        if(c>=1&&c<=8)pi_key(57+c,0);
        else if(c>='a'&&c<='z')pi_key(c-'a'+4,0);
        else if(c>='A'&&c<='Z')pi_key(c-'A'+4,2);
        else if(c>='0'&&c<='9')pi_key(c=='0'?39:c-'1'+30,0);
        else if(c==27||c==13||c==32||c==127||c==9)
            pi_key(c==27?41:c==13?40:c==32?44:c==127?42:43,0);
        else if(c==19)pi_key(22,1);
    }
}
