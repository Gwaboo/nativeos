// Native driver callbacks get the same private translation and integer
// execution profile as applications. Only a checked NRD1 reply is copied out.
#include "policy.h"
typedef struct {
    NxSpace space;
    uint32_t entry,generation,profile,match;
    NativePciMatch filter;
    char name[25],status[65];
} ModuleImage;

static NativeDriver *module_mail(ModuleImage *image){
    return (NativeDriver *)(image->space.data+NX_MAIL_OFFSET);
}
static NativePci *module_pci_mail(ModuleImage *image){
    return (NativePci *)(module_mail(image)+1);
}
static const char *module_call(ModuleImage *image,unsigned event,Device *d,uint32_t input){
    NativeDriver *m=module_mail(image);
    NativePci *pci=module_pci_mail(image);
    uint32_t id=d?d->id:0,cls=d?d->class_rev:0;
    // Preserve only the eight state words in the mailbox across calls.
    __builtin_memset(m,0,offsetof(NativeDriver,state));
    __builtin_memset(m->name,0,sizeof m->name);
    __builtin_memset(m->status,0,sizeof m->status);
    pci->match=event==ND_IDENTIFY?(NativePciMatch){.last=255}:image->filter;
    if(image->profile!=ND_PCI||(event!=ND_ATTACH&&event!=ND_REQUEST))
        pci->info=(NativePciInfo){0};
    m->event=event;m->input=input;m->id=id;m->class_rev=cls;m->generation=image->generation;
    NxFrame frame={.rip=NX_TEXT+image->entry};
    const char *why=nx_dispatch_limit(&image->space,&frame,4);
    if(why)return why;
    if((int)frame.rax)return "Driver declined the event.";
    if(!module_valid(m,event,image->profile,id,cls,image->generation))return "Invalid driver reply.";
    if(event==ND_IDENTIFY){
        if(!module_filter(m->profile,m->value,pci->match))return "Invalid PCI selection.";
        image->profile=m->profile;
        image->match=m->value;
        image->filter=pci->match;
        copy_text(image->name,sizeof image->name,m->name);
    }else if(!same_text(m->name,image->name))return "Driver name changed.";
    copy_text(image->status,sizeof image->status,m->status);
    return NULL;
}
static const char *module_prepare(ModuleImage *image,const uint8_t *code,unsigned bytes,unsigned entry){
    if(!code||!bytes||bytes>NX_MAX||entry>=bytes)return "Invalid driver image.";
    if(!nx_allocate(&image->space,NX_FULL,bytes))return "No private driver memory.";
    image->entry=entry;
    __builtin_memcpy(image->space.code,code,bytes);
    return module_call(image,ND_IDENTIFY,NULL,0);
}
