// Installed drivers run synchronously at ring 0 on the foreground CPU.
// Every callback returns before the host reads its mailbox reply.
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
static int module_inventory(unsigned index,PciInfo *p){
    if(!modules.count||index>=device_count)return 0;
    Module *m=module_owner(devices+index);
    if(!m)return 0;
    p->driver=m->image.name;
    p->generation=m->image.generation;
    p->irq=0;
    p->status=DEVICE_READY;
    p->reason=m->image.status;
    return 1;
}
static char module_message[77];
static const char *module_describe(Module *m){
    char *p=number(append_text(module_message,"Slot "),m->index+1);
    p=append_text(append_text(p,"   "),m->image.name);
    p=number(append_text(p,"   #"),m->image.generation);
    if(m->install)number(append_text(p,"   Install "),m->install);
    else append_text(p,"   Ready");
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
// Only successfully attached images enter the slot table. Replacement
// keeps the device binding and its PCI configuration until final unload.
static void module_detach(Module *m,int replacing){
    if(m->image.profile!=ND_EDU||pci_endpoint(m->device))
        module_call(&m->image,ND_DETACH,m->device,0);
    if(!replacing&&m->image.profile==ND_EDU)module_edu_restore(m,m->device);
    nx_release(&m->image.space);
}
static void module_retire(Module *m){
    module_detach(m,0);
    modules.slot[m->index]=NULL;
    modules.owner[m->device-devices]=0;
    modules.count--;
    pages_put((uintptr_t)m);
    desk.dirty=1;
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
static const char *module_attach(ModuleImage *candidate,unsigned slot,Device *target,Module **bound){
    *bound=NULL;
    Module *m=module_get(slot);
    if(slot&&!m)return "Unknown driver slot.";
    if(m&&m->install)return "Uninstall the saved driver before replacement.";
    if(m&&m->image.profile!=candidate->profile)return "Incompatible replacement.";
    if(modules.generation==UINT32_MAX)return "Driver generation exhausted.";
    Device *d=m?m->device:target?target:module_pick(candidate);
    if(!d||((target||m)&&!module_matches(candidate,d))||(!m&&module_owner(d)))return NULL;
    int created=!m;
    candidate->generation=++modules.generation;
    if(created){
        unsigned i=0;
        while(i<MAX_DEVICES&&modules.slot[i])i++;
        if(i==MAX_DEVICES)return "All driver slots are in use.";
        m=(Module *)(uintptr_t)pages_get(1,0);
        if(!m)return "No driver control page.";
        *m=(Module){.device=d,.index=i};
        if(candidate->profile==ND_EDU&&!module_edu_enable(m,d)){
            pages_put((uintptr_t)m);
            return "EDU unavailable.";
        }
    }
    uint32_t input=0;
    const char *error=module_sample(candidate,m,ND_ATTACH,&input);
    if(!error&&power_pending)error="Power action pending.";
    if(error){
        if(created){
            if(candidate->profile==ND_EDU)module_edu_restore(m,d);
            pages_put((uintptr_t)m);
        }
        return error;
    }
    if(!created)module_detach(m,1);
    m->image=*candidate;
    if(created)module_publish(m);
    else desk.dirty=1;
    *candidate=(ModuleImage){0};
    *bound=m;
    return NULL;
}
// Console installs, replacements and temporary diagnostic drivers share
// the same prepare, match, attach and release transaction under the lock.
typedef struct {
    const char *label,*source;
    unsigned profile,cls,mask;
} ModuleReader;
static const char *module_install_locked(unsigned slot,const uint8_t *code,unsigned length,unsigned entry,
                                         const ModuleReader *reader,Device *target,Module **bound){
    ModuleImage image={0};
    *bound=NULL;
    const char *why=module_prepare(&image,code,length,entry);
    if(!why&&reader&&(image.profile!=reader->profile||image.match||
       image.filter.cls!=reader->cls||image.filter.mask!=reader->mask||
       image.filter.first||image.filter.last!=255))why="Unexpected driver selection.";
    if(!why)why=module_attach(&image,slot,target,bound);
    nx_release(&image.space);
    return why;
}
static const char *module_load(unsigned slot,const uint8_t *code,unsigned length,unsigned entry){
    if(power_pending||modules.locked)return "Driver service busy.";
    modules.locked=1;
    Module *bound;
    const char *why=module_install_locked(slot,code,length,entry,NULL,NULL,&bound);
    modules.locked=0;
    if(why)return why;
    return bound?module_describe(bound):"No free matching device.";
}
static const char *module_run(unsigned slot){
    Module *m=module_get(slot);
    if(!m)return "Unknown driver slot.";
    if(power_pending||modules.locked)return "Driver is busy.";
    modules.locked=1;
    uint32_t input=0;
    const char *why=module_sample(&m->image,m,ND_REQUEST,&input);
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
    module_retire(m);
    modules.locked=0;
    return "Driver unloaded.";
}
// Called before power handoff. All callbacks are synchronous, so every
// binding is detached before this returns.
static int module_shutdown(void){
    if(modules.locked)return 0;
    modules.locked=1;
    for(unsigned i=0;i<MAX_DEVICES;i++)if(modules.slot[i])module_retire(modules.slot[i]);
    modules.locked=0;
    return 1;
}
