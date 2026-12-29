// One host-owned binding per PCI function, allocated only while in use.
// No pointer to a device or any host allocation crosses the process boundary.
#include "core/dma.h"
#include "edu.h"
typedef struct {
    NativeTimer alarm;
    ModuleImage image;
    EduPort port;
    EngineChannel channel;
    Device *device;
    unsigned index,ticket,expired,draining,quarantined;
} Module;
_Static_assert(sizeof(Module)<=4096,"driver control page");
enum { MODULE_WORDS=(MAX_DEVICES+63)/64 };
static struct {
    Module *slot[MAX_DEVICES];
    uint64_t pending[MODULE_WORDS],ready[MODULE_WORDS],irq;
    unsigned count,generation,locked,more,waiting;
} modules;
static uint64_t module_bit(const Module *m){return UINT64_C(1)<<(m->index&63);}
static void module_alarm(NativeTimer *alarm,uint64_t late){
    (void)late;
    Module *m=(Module *)alarm;
    m->expired=1;
    modules.ready[m->index/64]|=module_bit(m);
    modules.more=1;
}
static void module_unwatch(Module *m){
    unsigned word=m->index/64;
    uint64_t bit=module_bit(m);
    if(modules.pending[word]&bit){
        modules.waiting--;
        modules.pending[word]&=~bit;
        timer_cancel(&m->alarm);
    }
    modules.ready[word]&=~bit;
    m->expired=0;
}
static int module_submit(Module *m,ModuleImage *image){
    const NativeDriver *reply=module_mail(image);
    if(reply->op==ND_IDLE)return 1;
    if(image->profile!=ND_EDU||m->draining||channel_busy(&m->channel))return 0;
    uint64_t end=channel_deadline(ordered_time(),ticks_ms(1500));
    m->ticket=channel_begin(&m->channel,end);
    if(!m->ticket)return 0;
    m->alarm.fire=module_alarm;
    if(!modules.waiting)modules.irq=module_irqs;
    if(!timer_at_ticks(end,&m->alarm)||!edu_submit(&m->port,reply->value)){
        timer_cancel(&m->alarm);
        channel_quiesce(&m->channel);
        return 0;
    }
    modules.pending[m->index/64]|=module_bit(m);
    modules.waiting++;
    return 1;
}
static int module_supports(unsigned profile,Device *d){
    if(profile==ND_EDU)return edu_available(d);
    unsigned bar=profile==ND_PCH?0:5;
    return module_sensor(profile,d->id,d->class_rev)&&d->assigned&&
           d->length[bar]>=(bar?16u:12u)&&pci_base(d,bar)>=0x100000;
}
static int module_input(unsigned profile,Module *m,uint32_t *value){
    Device *d=m->device;
    if(!module_supports(profile,d))return 0;
    if(profile==ND_EDU)return edu_invert(&m->port,0x3144524e,value);
    unsigned bar=profile==ND_PCH?0:5;
    if(pci_read(d->key,8)!=d->class_rev||pci_read(d->key,16+4*bar)!=d->bar[bar]||
       ((d->bar[bar]&6)==4&&(bar==5||pci_read(d->key,20+4*bar)!=d->bar[bar+1])))return 0;
    volatile UINT8 *p=mapped(d,bar,bar?16:12);
    if(!p)return 0;
    if(profile==ND_PCH){
        if(!(p[8]&1))return 0;
        *value=(*(volatile UINT16 *)p)&511;
    }else{
        if(!(mm32(p,4)&0x80000000u))return 0;
        *value=mm32(p,12);
    }
    return 1;
}
