// One exclusive level-triggered pin on the BSP. The ISR masks the line
// before EOI. Re-arm only after the owner flushes its cause acknowledgement.
volatile UINT32 *volatile intx_io;
volatile UINT64 *intx_events;
UINT32 intx_index;
static UINT32 pin_key,pin_low,pin_high;
enum { PIN_LOW=0xa000|VECTOR_INTX, PIN_MASK=1u<<16 };
static UINT32 pin_read(volatile UINT32 *io,unsigned reg){
    io[0]=reg;
    return io[4];
}
static int pin_write(volatile UINT32 *io,unsigned reg,UINT32 value){
    io[0]=reg;
    io[4]=value;
    return io[4]==value;
}
static int intx_release(const Device *d){
    volatile UINT32 *io=intx_io;
    if(!io||d->key!=pin_key)return 0;
    if(!pin_write(io,intx_index,PIN_LOW|PIN_MASK))return 0;
    intx_io=NULL;
    return pin_write(io,intx_index+1,pin_high)&&pin_write(io,intx_index,pin_low);
}
static int intx_claim(const Device *d,volatile UINT64 *events){
    if(!d||!events||intx_io||!mp_table||dma_guard.allows||hardware.pci_incomplete||
       pci_read(d->key,0)!=d->id||(pci_read(d->key,4)&0x406)!=0x406)return 0;
    if(pci_read(d->key,4)&(1u<<20)){
        PciCaps caps=pci_caps(d->key);
        if(!caps.complete||caps.msi||caps.msix)return 0;
    }
    unsigned pin=(pci_read(d->key,60)>>8)&255,input=0,id=cpu_leaf(1,0).b>>24;
    UINT32 base=pin_target(mp_table,d->key,pin,&input);
    if(!base||(base&4095)||id>=255||input>119||span_type(mapping_types,base,4096)!=MT_UC)return 0;
    for(unsigned i=0;i<device_count;i++){
        UINT32 other=devices[i].key;
        if(other!=d->key&&!((other^d->key)&~0x700u)&&((pci_read(other,60)>>8)&255)==pin)return 0;
    }
    volatile UINT32 *io=(void *)(UINTN)base;
    UINT32 version=pin_read(io,1);
    if(version==~0u||input>((version>>16)&255))return 0;
    intx_index=16+input*2;
    pin_low=pin_read(io,intx_index);
    pin_high=pin_read(io,intx_index+1);
    if((pin_low&0x15000)!=PIN_MASK||(pin_high&0x10000))return 0;
    if(!pin_write(io,intx_index+1,id<<24)||!pin_write(io,intx_index,PIN_LOW|PIN_MASK)){
        pin_write(io,intx_index+1,pin_high);
        pin_write(io,intx_index,pin_low);
        return 0;
    }
    pin_key=d->key;
    intx_events=events;
    fence();
    intx_io=io;
    return IRQ_INTX;
}
static void intx_rearm(void){
    intx_io[0]=intx_index;
    intx_io[4]=PIN_LOW;
}
static int intx_enable(const Device *d){
    if(!intx_io||pin_key!=d->key||pci_read(d->key,0)!=d->id)return 0;
    pci_write16(d->key,4,pci_read(d->key,4)&~0x400u);
    if(pci_read(d->key,4)&0x400)return 0;
    intx_rearm();
    return 1;
}
