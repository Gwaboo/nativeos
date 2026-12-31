// One event ring per controller. PC routing chooses MSI-X, MSI or shared INTx.
static int usb_irq_start(Device *d,unsigned *mode,IntxSource *pin,volatile UINT32 *iman){
    *mode=irq_prepare(d,VECTOR_USB,1,pin,&usb_irqs,iman,iman);
    return irq_arm(d,mode,1,pin);
}
static int usb_irq_stop(Device *d,unsigned *mode,IntxSource *pin){
    return irq_stop(d,mode,pin);
}
