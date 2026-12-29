// Local and SSH diagnostics compile only the three built-in readers. No
// path, source text, PCI address or DMA request comes from the caller.
#ifdef NATIVE_TINYCC
static const struct {
    const char *label,*source;
    unsigned profile,cls,mask;
} module_readers[]={
    {"PCI",tiny_driver_pci,ND_PCI,0x0c0500,0xffff00},
    {"PCH",tiny_driver_pch,ND_PCH,0,0},
    {"SATA",tiny_driver_sata,ND_SATA,0,0}
};
static int module_check_one(Report *r,unsigned i,unsigned char *scratch){
    const char *src=module_readers[i].source;
    NativeCResult result;
    TinyImage file=tiny_x64(src,str_count(src),&result,scratch,device_turn);
    const char *error=result.error;
    if(!error&&(power_pending||modules.locked))error="Driver service busy.";
    if(error){say(r,"FAIL ");say(r,error);return -1;}

    // Keep the service available during compilation. Hold ownership only
    // for the probe, request and release of this temporary binding.
    modules.locked=1;
    ModuleImage image={0};
    error=module_prepare(&image,file.file+NX64_HEADER,file.length-NX64_HEADER,file.entry);
    if(!error&&(image.profile!=module_readers[i].profile||image.match||
       image.filter.cls!=module_readers[i].cls||image.filter.mask!=module_readers[i].mask||
       image.filter.first||image.filter.last!=255))error="Unexpected driver selection.";
    Device *d=error?NULL:module_pick(&image);
    if(d){
        bdf(r,d);say(r,"  ");
        const char *message=module_attach(&image,0);
        Module *m=module_owner(d);
        if(!m)error=message;
        else{
            uint32_t value;
            if(!m->attached||m->quarantined||m->port.dev)error="Unexpected binding.";
            else if(!module_input(&m->image,m,&value))error="Device reading unavailable.";
            else error=module_call(&m->image,ND_REQUEST,d,value);
            if(!error){
                if(!m->image.status[0])error="Missing driver result.";
                else if(m->image.profile==ND_PCH&&(value<100||value>400))error="Sensor unavailable.";
                else say(r,m->image.status);
            }
            if(module_retire(m)!=1||module_owner(d))error="Driver release failed.";
        }
    }
    nx_release(&image.space);
    modules.locked=0;
    if(error){say(r,"FAIL ");say(r,error);return -1;}
    if(!d){say(r,"SKIP no free matching device");return 0;}
    say(r,"  PASS");
    return 1;
}
#endif
static int module_check(Report *r){
#ifdef NATIVE_TINYCC
    static int checking;
    if(checking||power_pending||modules.locked){
        say(r,"Driver service busy.\r\n");return -(int)r->n;
    }
    uint64_t base=pages_get(RV_RAM/4096,0);
    if(!base){say(r,"No free compiler memory.\r\n");return -(int)r->n;}
    checking=1;
    unsigned passed=0,skipped=0,failed=0;
    for(unsigned i=0;i<sizeof module_readers/sizeof module_readers[0];i++){
        say(r,module_readers[i].label);say(r,"  ");
        int rc=module_check_one(r,i,(unsigned char *)(uintptr_t)base);
        say(r,"\r\n");
        passed+=rc>0;skipped+=!rc;failed+=rc<0;
        if(power_pending)break;
    }
    if(!pages_put(base)){say(r,"Compiler memory release failed.\r\n");failed++;}
    checking=0;
    say(r,"Driver check | passed ");rnumber(r,passed,10,1);
    say(r," | skipped ");rnumber(r,skipped,10,1);
    say(r," | failed ");rnumber(r,failed,10,1);say(r,"\r\n");
    return failed?-(int)r->n:(int)r->n;
#else
    say(r,"Driver check unavailable without TinyCC.\r\n");
    return -(int)r->n;
#endif
}
