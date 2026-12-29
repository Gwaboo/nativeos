// Exercise the local loader on two independent QEMU EDU PCI functions.
// The files are compiled on the target and only touch the disposable disk.
#define VM_MODULE HOME_PATH "/driver.nx64"
static void vm_driver_build(const char *example,const char *source){
    note_reset();
    terminal_driver(example);
    if(!pad.dirty)stop("VM driver example unavailable");
    if(source)copy_text(pad.text,sizeof pad.text,source);
    note_command(NOTE_CMD_BUILD);
    if(pad.prompt!=NOTE_SAVE||!pad.executable)stop("VM driver build");
    copy_text(pad.name,sizeof pad.name,VM_MODULE);
    note_confirm();
    if(pad.prompt||!ws_idle())stop("VM driver file");
    note_reset();
    desktop_key(HID_W,MOD_CTRL);vm_elapsed_pump();
}
static void vm_driver_wait(void){
    UINT64 end=ticks()+3*hz;
    while(modules.waiting){
        if(!tick_before(ticks(),end))stop("VM driver timeout");
        engine_dispatch();
        if(modules.waiting)engine_wait(end,0);
    }
}
static void vm_modules(void){
    vm_driver_build("example edu",NULL);
    UINT64 before=available,irq=module_irqs;
    terminal_driver("load " VM_MODULE);
    Module *a=module_get(1);
    if(!a)stop(term.lines[(term.written+95)%96]);
    terminal_driver("load " VM_MODULE);
    Module *b=module_get(2);
    if(!b)stop(term.lines[(term.written+95)%96]);
    if(a->device==b->device||a->port.page==b->port.page||
       a->image.space.tables==b->image.space.tables)stop("VM driver resource alias");
    terminal_driver("load " VM_MODULE);
    if(modules.count!=2||!same_text(term.lines[(term.written+95)%96],"No free matching device."))
        stop("VM driver exclusive claim");
    vm_driver_wait();
    if(module_get(1)!=a||module_get(2)!=b||module_irqs-irq<2||
       !same_text(a->image.status,"DMA verified")||!same_text(b->image.status,"DMA verified"))
        stop("VM concurrent DMA");
    PciInfo p={0};
    if(!module_inventory(a->device-devices,&p)||p.generation!=a->image.generation||
        !p.irq||p.status!=DEVICE_READY||!same_text(p.driver,"EDU DMA"))stop("VM driver inventory");
    unsigned old=a->image.generation;
    terminal_driver("replace 1 " VM_MODULE);
    if(module_get(1)!=a||a->image.generation<=old)stop("VM driver replacement");
    vm_driver_wait();
    if(module_get(1)!=a||!same_text(a->image.status,"DMA verified"))stop("VM replaced DMA");
    old=a->image.generation;
    if(ws_change(13,VM_MODULE,NULL))stop("VM driver remove");
    vm_driver_build("example edu","#include <driver.h>\nint main(void){"
        "driver_bind(ND_EDU,\"Decline\");return driver_event()==ND_ATTACH;}");
    terminal_driver("replace 1 " VM_MODULE);
    if(module_get(1)!=a||a->image.generation!=old||
       !same_text(term.lines[(term.written+95)%96],"Driver declined the event."))
        stop("VM driver failed replacement");
    terminal_driver("run 1");vm_driver_wait();
    if(module_get(1)!=a||!same_text(a->image.status,"DMA verified")||
       module_mail(&a->image)->state[0]!=0x4e440002)stop("VM driver state");
    terminal_driver("run 2");
    terminal_driver("unload 2");
    if(!module_get(2)||!b->draining||!channel_draining(&b->channel))stop("VM driver pending unload");
    vm_driver_wait();
    if(module_get(2)||modules.count!=1)stop("VM driver drain");
    terminal_driver("run 1");
    if(module_shutdown()!=0)stop("VM driver pending shutdown");
    vm_driver_wait();
    if(module_shutdown()!=1||module_get(1)||modules.count||modules.waiting||
       available!=before||ws_change(13,VM_MODULE,NULL))stop("VM driver release");
    vm_driver_build("example sata",NULL);
    terminal_driver("load " VM_MODULE);
    a=module_get(1);
    if(!a)stop(term.lines[(term.written+95)%96]);
    if(a->image.profile!=ND_SATA||a->port.page||!a->image.status[0])stop("VM driver SATA");
    terminal_driver("run 1");
    terminal_driver("unload 1");
    if(modules.count||ws_change(13,VM_MODULE,NULL))stop("VM driver sensor cleanup");
}
#undef VM_MODULE
