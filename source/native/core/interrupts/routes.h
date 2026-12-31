// Pin-capable drivers keep the device masked until its cause registers
// are ready. Never switch a failed or already active message route to INTx.
static unsigned irq_prepare(Device *d,UINT16 vector,unsigned slots,IntxSource *pin,
                            volatile UINTN *events,volatile UINT32 *status,volatile UINT32 *mask){
    if(!clock_ready||!d)return IRQ_NONE;
    if(d->msi||d->msix)return device_vectors(d,vector,slots);
#ifdef __i386__
    (void)pin;(void)events;(void)status;(void)mask;
    return IRQ_NONE;
#else
    return intx_claim(d,pin,0,events,status,mask);
#endif
}
// Clear the published mode only after a confirmed teardown. A busy
// worker may still be using the pin record and its device registers.
static __attribute__((cold)) int irq_stop(Device *d,unsigned *mode,IntxSource *pin){
    if(!*mode)return 1;
#ifdef __i386__
    (void)pin;
#else
    if(*mode==IRQ_INTX){
        if(!pin||!intx_release(pin))return 0;
    }else
#endif
    if(!device_interrupts(d,*mode,0,0))return 0;
    *mode=IRQ_NONE;
    return 1;
}
static __attribute__((cold)) int irq_arm(Device *d,unsigned *mode,unsigned slots,IntxSource *pin){
    if(!*mode)return 0;
#ifndef __i386__
    if(*mode==IRQ_INTX){if(pin&&intx_enable(pin))return 1;}
    else
#endif
    if(device_interrupts(d,*mode,slots,1))return 1;
    irq_stop(d,mode,pin);
    return 0;
}
static int device_irq_start(Device *d,UINT16 vector,unsigned slots,unsigned *mode){
    *mode=device_vectors(d,vector,slots);
    return irq_arm(d,mode,slots,NULL);
}
