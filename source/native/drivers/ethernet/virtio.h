// Modern PCI transport, one RX/TX pair and a shared MSI-X vector.
// Negotiate MAC, link status and VERSION_1 only: no offloads or merged RX.
enum { V_ACK=1, V_DRIVER=2, V_DRIVER_OK=4, V_FEATURES_OK=8 };
struct VCommon {
    UINT32 device_select,device_bits,driver_select,driver_bits;
    UINT16 vector,queues;
    UINT8 status,generation;
    UINT16 select,size,irq,enable,offset;
    UINT64 desc,avail,used;
};
_Static_assert(sizeof(VCommon)==56,"virtio PCI common config");
typedef struct {
    volatile VCommon *common;
    volatile UINT8 *notify,*config;
    UINT32 length,multiplier;
} VTransport;
static int vnet_caps(Device *d,VTransport *v){
    unsigned key=d->key,at=pci_read(key,0x34)&255;
    for(unsigned i=0;at&&i<48;i++){
        if(at<64||at>252||(at&3))return 0;
        unsigned header=pci_read(key,at),type=header>>24,next=(header>>8)&255;
        if((header&255)==9&&(type==1||type==2||type==4)){
            unsigned n=(header>>16)&255;
            if(n<(type==2?20u:16u)||at+n>256)return 0;
            unsigned b=pci_read(key,at+4)&255;
            UINT64 addr=pci_base(d,b),off=pci_read(key,at+8),len=pci_read(key,at+12);
            if(addr<0x100000||addr>=0x7ffe00000000ULL||off+len>d->length[b]||
               (off&3)||len<(type==1?56u:type==2?2u:8u)||!cache_mmio(addr+off,len))return 0;
            volatile void *base=(void *)(UINTN)(addr+off);
            if(type==1)v->common=base;
            if(type==4)v->config=base;
            if(type==2){
                v->notify=base;v->length=len;
                v->multiplier=pci_read(key,at+16);
            }
        }
        at=next;
    }
    return !at&&v->common&&v->notify&&v->config;
}
static int vnet_queue(VTransport *v,VQueue *q,unsigned index,unsigned count){
    volatile VCommon *c=v->common;
    c->select=index;
    UINT64 off=(UINT64)c->offset*v->multiplier;
    if(c->enable||c->size<count||(off&1)||off+2>v->length)return 0;
    q->notify=(volatile UINT16 *)(v->notify+off);
    c->size=count;
    c->irq=0;
    if(c->irq||c->size!=count)return 0;
    c->desc=(UINTN)q->mem->desc;
    c->avail=(UINTN)&q->mem->flags;
    c->used=(UINTN)&q->mem->device_flags;
    c->enable=1;
    return c->enable==1;
}
static int vnet_stop(void){
    volatile VCommon *c=virt.common;
    c->status=0;
    pci_write16(nic_key,4,pci_read(nic_key,4)&~4u);
    return !c->status&&!(pci_read(nic_key,4)&4)&&irq_stop(pci_device(nic_key),&msi_live,NULL);
}
static void vnet_open(Device *d){
    VTransport v={0};
    if(!d->assigned||!d->msix||!clock_ready||(d->class_rev>>8)!=0x020000||
       !device_irq_available(d,NULL)||!dma_region(ring,sizeof *ring,1)||
       !vnet_caps(d,&v)||!dma_access(d->key,ring,sizeof *ring))return;
    UINT16 cmd=pci_read(d->key,4);
    // Firmware may leave bus mastering enabled after ExitBootServices.
    pci_write16(d->key,4,(cmd|0x402)&~4u);
    if((pci_read(d->key,4)&6)!=2)return;
    volatile VCommon *c=v.common;
    c->status=0;
    if(c->status)goto restore;
    c->status=V_ACK;
    c->status=V_ACK|V_DRIVER;
    c->device_select=1;
    if(!(c->device_bits&1))goto restore;
    c->device_select=0;
    unsigned bits=(1u<<5)|(1u<<16);
    if((c->device_bits&bits)!=bits)goto restore;
    c->driver_select=0;c->driver_bits=bits;
    c->driver_select=1;c->driver_bits=1;
    const UINT8 agreed=V_ACK|V_DRIVER|V_FEATURES_OK;
    c->status=agreed;
    if(c->status!=agreed||c->queues<2)goto restore;
    for(unsigned i=0;i<6;i++)mac[i]=v.config[i];
    if((mac[0]&1)||!(mac[0]|mac[1]|mac[2]|mac[3]|mac[4]|mac[5]))goto restore;
    VRing *queues=dma_alloc32(d->key,(2*sizeof(VRing)+4095)/4096,1);
    if(!queues)goto restore;
    zero((UINT8 *)queues,2*sizeof(VRing));
    virt.rx.mem=queues;
    virt.tx.mem=queues+1;
    nic_key=d->key;
    virt.common=c;
    virt.config=v.config;
    pci_write16(nic_key,4,cmd|0x406);
    if(!device_irq_start(d,VECTOR_ETHER,1,&msi_live)||msi_live!=IRQ_MSIX)goto cancel;
    c->vector=0;
    if(c->vector||!vnet_queue(&v,&virt.rx,0,NR)||!vnet_queue(&v,&virt.tx,1,NT))goto cancel;
    dma_coherent=1;
    ring_init();
    c->status=agreed|V_DRIVER_OK;
    if(c->status!=(agreed|V_DRIVER_OK))goto cancel;
    vq_notify(&virt.rx,0);
    return;
cancel:
    if(!vnet_stop())stop("VirtIO shutdown unconfirmed");
    ring_cancel();
    pages_put((UINTN)queues);
    nic_key=0;
    zero((UINT8 *)&virt,sizeof virt);
restore:
    c->status=0;
    pci_write16(d->key,4,cmd&~4u);
}
