// Driver files execute only on the foreground CPU. The host installs the
// binding after a complete probe. IRQ handlers only increment module_irqs.
#include "image.h"
#include "transport.h"
static Module *module_get(unsigned slot){
    return slot&&slot<=MAX_DEVICES?modules.slot[slot-1]:NULL;
}
static Module *module_owner(const Device *d){
    return module_get(modules.owner[d-devices]);
}
static void module_publish(Module *m){
    modules.slot[m->index]=m;
    modules.owner[m->device-devices]=m->index+1;
    modules.count++;
    desk.dirty=1;
}
// A failed admission can still own DMA state. Retain its slot without
// invoking the guest again when attach was never accepted.
static const char *module_retain(Module *m,ModuleImage *candidate){
    m->image=*candidate;
    *candidate=(ModuleImage){0};
    m->draining=m->quarantined=1;
    module_publish(m);
    return "Device stop unconfirmed. Slot quarantined.";
}
static const char *module_label(Module *m){
    if(m->quarantined)return "Quarantined";
    if(m->draining)return "Draining";
    return channel_busy(&m->channel)?"DMA active":"Ready";
}
static int module_inventory(unsigned index,PciInfo *p){
    if(!modules.count||index>=device_count)return 0;
    Module *m=module_owner(devices+index);
    if(!m)return 0;
    p->driver=m->image.name;
    p->generation=m->image.generation;
    p->irq=m->port.dev!=NULL;
    p->status=m->quarantined?DEVICE_FAILED:m->draining?DEVICE_DRAINING:
        channel_busy(&m->channel)?DEVICE_RUNNING:DEVICE_READY;
    p->reason=m->quarantined?"DMA not released":m->image.status;
    return 1;
}
static char module_message[77];
static const char *module_describe(Module *m){
    char *p=number(append_text(module_message,"Slot "),m->index+1);
    p=append_text(append_text(p,"   "),m->image.name);
    p=number(append_text(p,"   #"),m->image.generation);
    append_text(append_text(p,"   "),module_label(m));
    return module_message;
}
static void module_list(void){
    if(!modules.count){terminal_line("No local drivers loaded.");return;}
    for(unsigned i=0;i<MAX_DEVICES;i++){
        Module *m=modules.slot[i];
        if(!m)continue;
        terminal_line(module_describe(m));
        if(*m->image.status)terminal_line(m->image.status);
    }
}
// Quiescence is a hardware observation. Neither elapsed time nor a callback
// return transfers ownership of a page. Retain uncertain bindings for retry.
static int module_retire(Module *m){
    if(!m->draining){
        m->draining=1;
        if(channel_live(&m->channel))channel_cancel(&m->channel,m->ticket);
    }
    int rc=edu_unbind(&m->port);
    desk.dirty=1;
    if(!rc&&!m->expired&&channel_busy(&m->channel))return 0;
    module_unwatch(m);
    if(rc!=1){m->quarantined=1;return -1;}
    channel_quiesce(&m->channel);
    // This is a final notification with zero hardware privileges. A faulty
    // callback cannot retain the binding or request another transfer.
    if(m->image.space.tables&&m->attached)module_call(&m->image,ND_DETACH,m->device,0);
    nx_release(&m->image.space);
    modules.slot[m->index]=NULL;
    modules.owner[m->device-devices]=0;
    modules.count--;
    pages_put((uintptr_t)m);
    return 1;
}
static Device *module_pick(const ModuleImage *image){
    Device *choice=NULL;
    for(unsigned i=0;i<device_count;i++){
        Device *d=devices+i;
        if(modules.owner[i]||!module_matches(image,d))continue;
        if(!choice||d->key<choice->key)choice=d;
    }
    return choice;
}
// Selection and attach run under the same lock. A missing device is a
// skipped diagnostic. Only the interactive loader turns it into an error.
static const char *module_attach(ModuleImage *candidate,unsigned slot,Module **bound){
    *bound=NULL;
    Module *m=module_get(slot);
    if(slot&&(!m||m->draining||channel_busy(&m->channel)))
        return "Choose a ready driver slot.";
    if(m&&m->image.profile!=candidate->profile)return "Incompatible replacement.";
    if(modules.generation==UINT32_MAX)return "Driver generation exhausted.";
    Device *d=m?m->device:module_pick(candidate);
    if(!d||(m&&!module_matches(candidate,d)))return NULL;
    candidate->generation=++modules.generation;
    if(!m){
        unsigned i=0;
        while(i<MAX_DEVICES&&modules.slot[i])i++;
        if(i==MAX_DEVICES)return "All driver slots are in use.";
        m=(Module *)(uintptr_t)pages_get(1,0);
        if(!m)return "No driver control page.";
        *m=(Module){.device=d,.index=i};
        if(candidate->profile==ND_EDU){
            const char *error=edu_bind(&m->port,d);
            if(error){
                if(m->port.dev)return module_retain(m,candidate);
                pages_put((uintptr_t)m);
                return error;
            }
        }
    }
    // Preserve the old generation through all fallible work. Replacement
    // reuses its idle host port, never its page tables or user memory.
    uint32_t input;
    const char *error=module_sample(candidate,m,ND_ATTACH,&input);
    if(!error&&power_pending)error="Power action pending.";
    if(!error&&!module_submit(m,candidate))error="Transfer refused.";
    if(error){
        if(!slot){
            if(edu_unbind(&m->port)==1)pages_put((uintptr_t)m);
            else return module_retain(m,candidate);
        }
        return error;
    }
    if(slot){
        module_call(&m->image,ND_DETACH,d,0);
        nx_release(&m->image.space);
    }
    m->image=*candidate;
    m->attached=1;
    if(!slot)module_publish(m);
    else desk.dirty=1;
    *candidate=(ModuleImage){0};
    *bound=m;
    return NULL;
}
static const char *module_load(unsigned slot,const uint8_t *code,unsigned length,unsigned entry){
    if(power_pending||modules.locked)return "Driver service busy.";
    modules.locked=1;
    ModuleImage candidate={0};
    const char *why=module_prepare(&candidate,code,length,entry);
    Module *bound=NULL;
    if(!why)why=module_attach(&candidate,slot,&bound);
    nx_release(&candidate.space);
    modules.locked=0;
    if(why)return why;
    return bound?module_describe(bound):"No free matching device.";
}
static const char *module_run(unsigned slot){
    Module *m=module_get(slot);
    if(!m)return "Unknown driver slot.";
    if(power_pending||modules.locked||m->draining||channel_busy(&m->channel))
        return "Driver is busy or draining.";
    modules.locked=1;
    uint32_t input;
    const char *why=module_sample(&m->image,m,ND_REQUEST,&input);
    if(!why&&!module_submit(m,&m->image))why="Transfer refused.";
    if(why)module_retire(m);
    else if(*m->image.status)terminal_line(m->image.status);
    modules.locked=0;
    desk.dirty=1;
    return why?why:module_describe(m);
}
static const char *module_unload(unsigned slot){
    Module *m=module_get(slot);
    if(!m)return "Unknown driver slot.";
    if(modules.locked)return "Driver service busy.";
    modules.locked=1;
    int rc=module_retire(m);
    modules.locked=0;
    return rc>0?"Driver unloaded.":rc?"Device stop unconfirmed. Slot quarantined.":"Draining driver.";
}
#include "events.h"
