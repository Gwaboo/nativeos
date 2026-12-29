// The guest declares a PCI match. Only host code chooses which fixed
// observations and operations a matching function can provide.
static int module_pch(Device *d){
    return (d->id==0xa2b18086||d->id==0xa1318086)&&(d->class_rev>>8)==0x118000&&
           d->assigned&&d->length[0]>=12&&pci_base(d,0)>=0x100000;
}
static int module_sata(Device *d){
    return (d->class_rev>>8)==0x010601&&d->assigned&&d->length[5]>=16&&pci_base(d,5)>=0x100000;
}
static int module_pci_free(Device *d){
    return !module_reserved(d);
}
static int module_snapshot(ModuleImage *image,Module *m,uint32_t *value){
    Device *d=m->device;
    unsigned key=d->key;
    if(pci_read(key,0)!=d->id||pci_read(key,8)!=d->class_rev)return 0;
    unsigned header=(pci_read(key,12)>>16)&127,command=pci_read(key,4);
    if(header>1||command==UINT32_MAX)return 0;
    NativePciInfo snapshot={.command=command&65535u,.status=command>>16,
        .flags=(d->msi?ND_PCI_MSI:0)|(d->msix?ND_PCI_MSIX:0)};
    // Offset 0x2c has a different meaning on a bridge.
    if(!header){
        snapshot.subsystem=pci_read(key,0x2c);
        snapshot.flags|=ND_PCI_SUBSYSTEM;
    }
    if(pci_read(key,0)!=d->id)return 0;
    module_pci_mail(image)->info=snapshot;
    *value=0;
    return 1;
}
static int module_invert(ModuleImage *image,Module *m,uint32_t *value){
    (void)image;
    return edu_invert(&m->port,0x3144524e,value);
}
static int module_sensor(ModuleImage *image,Module *m,uint32_t *value){
    Device *d=m->device;
    unsigned bar=image->profile==ND_PCH?0:5;
    if(pci_read(d->key,8)!=d->class_rev||pci_read(d->key,16+4*bar)!=d->bar[bar]||
       ((d->bar[bar]&6)==4&&(bar==5||pci_read(d->key,20+4*bar)!=d->bar[bar+1])))return 0;
    volatile UINT8 *p=mapped(d,bar,bar?16:12);
    if(!p)return 0;
    if(!bar){
        if(!(p[8]&1))return 0;
        *value=(*(volatile UINT16 *)p)&511;
    }else{
        if(!(mm32(p,4)&0x80000000u))return 0;
        *value=mm32(p,12);
    }
    return 1;
}
static const struct {
    int (*accept)(Device *);
    int (*sample)(ModuleImage *,Module *,uint32_t *);
} module_profiles[]={
    [ND_EDU]={edu_available,module_invert},
    [ND_PCH]={module_pch,module_sensor},
    [ND_SATA]={module_sata,module_sensor},
    [ND_PCI]={module_pci_free,module_snapshot}
};
static int module_matches(const ModuleImage *image,Device *d){
    unsigned rev=d->class_rev&255;
    const NativePciMatch *f=&image->filter;
    return (d->id&65535u)&&(d->id&65535u)!=65535u&&
           (!image->match||image->match==d->id)&&((d->class_rev>>8)&f->mask)==f->cls&&
           rev>=f->first&&rev<=f->last&&module_profiles[image->profile].accept(d);
}
// Recheck the live device before each observation, including replacements.
static const char *module_sample(ModuleImage *image,Module *m,unsigned event,uint32_t *value){
    if(!module_matches(image,m->device)||!module_profiles[image->profile].sample(image,m,value))
        return "Device reading unavailable.";
    return module_call(image,event,m->device,*value);
}
