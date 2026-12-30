// Exercise the real loader, timer queue, resource leases and event dispatcher.
// EDU register-level tests live in edu_test.c. Here we control exactly when a
// device relinquishes DMA and when a guest accepts or rejects a callback.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/timers/queue.h"
#include "drivers/modules/policy.h"

typedef uint8_t UINT8;
typedef uint16_t UINT16;
enum { MAX_DEVICES=128, DEVICE_FAILED, DEVICE_DRAINING, DEVICE_RUNNING, DEVICE_READY };
typedef struct {uint32_t key,id,class_rev,assigned,bar[6],length[6],msi,msix;} Device;
typedef struct {unsigned irq,generation,status; const char *driver,*reason;} PciInfo;
static Device devices[MAX_DEVICES];
static Device *reserved;
static int module_reserved(const Device *d){return d==reserved;}
static unsigned device_count,power_pending,controls,spaces,ports,detached,completed,lines;
static uint64_t module_irqs,now;
static struct {int dirty;} desk;
static TimerQueue timers;
static uint64_t ordered_time(void){return now;}
static uint64_t ticks_ms(unsigned n){return n;}
static int timer_at_ticks(uint64_t t,NativeTimer *p){return queue_set(&timers,now,t,p);}
static int timer_cancel(NativeTimer *p){return queue_cancel(&timers,p);}
static char *append_text(char *dst,const char *s){strcpy(dst,s);return dst+strlen(s);}
static char *number(char *dst,unsigned n){return dst+sprintf(dst,"%u",n);}
static int same_text(const char *a,const char *b){return !strcmp(a,b);}
static void copy_text(char *a,unsigned n,const char *b){assert(strlen(b)<n);strcpy(a,b);}
static void terminal_line(const char *s){assert(*s&&strlen(s)<=76);lines++;}
static uintptr_t pages_get(unsigned n,int dma){
    assert(n==1&&!dma);
    void *p=calloc(1,4096);
    assert(p);controls++;
    return (uintptr_t)p;
}
static int pages_put(uintptr_t p){assert(p&&controls);controls--;free((void *)p);return 1;}

#define NATIVE_MODULE_EDU_H
typedef struct {Device *dev; unsigned busy,word,done,uncertain;} EduPort;
static int edu_available(Device *d){return d->id==0x11e81234&&d->assigned;}
static unsigned deny;
static const char *edu_bind(EduPort *p,Device *d){
    assert(!p->dev&&edu_available(d));
    if(deny==1)return "No DMA isolation.";
    p->dev=d;ports++;
    if(deny==2){p->uncertain=1;return "Unconfirmed rollback.";}
    return NULL;
}
static int edu_invert(EduPort *p,uint32_t n,uint32_t *v){assert(p->dev);*v=~n;return 1;}
static int edu_submit(EduPort *p,uint32_t v){
    assert(p->dev&&!p->busy);p->busy=1;p->done=0;p->word=v;return 1;
}
static int edu_complete(EduPort *p,uint32_t *v){
    assert(p->dev&&p->busy);
    if(!p->done)return 0;
    p->busy=0;*v=p->word;return 1;
}
static int edu_unbind(EduPort *p){
    if(!p->dev)return 1;
    if(p->uncertain)return -1;
    if(p->busy&&!p->done)return 0;
    assert(ports);ports--;*p=(EduPort){0};return 1;
}
static uint32_t regs[4];
static unsigned config[3],reads,absent_at;
static uint32_t pci_base(Device *d,unsigned bar){return d->bar[bar];}
static uint32_t pci_read(unsigned key,unsigned off){
    Device *d=devices+key;
    if(++reads==absent_at)return UINT32_MAX;
    if(off==4)return config[0];
    if(off==12)return config[1];
    if(off==0x2c)return config[2];
    if(off==8)return d->class_rev;
    if(off==0)return d->id;
    assert(off>=16&&off<=36);
    return d->bar[(off-16)/4];
}
static volatile UINT8 *mapped(Device *d,unsigned bar,unsigned size){
    assert(d->length[bar]>=size);return (volatile UINT8 *)regs;
}
static uint32_t mm32(volatile UINT8 *p,unsigned off){return *(volatile uint32_t *)(p+off);}

// A two-byte fixture represents a driver's profile and behaviour.
enum { NX_FULL=NX_MAX/4096, NX_TEXT=0x400000 };
enum { GOOD, REJECT, BAD_OP, WRONG_PROFILE, BAD_COMPLETE, CRASH, RENAMED, SPECIFIC };
#define NATIVE_MODULE_HOST_TEST 1
typedef struct {uint64_t tables,cr3; uint8_t *code,*data,*stack;} DriverSpace;
static int r0_allocate(DriverSpace *s,const uint8_t *code,unsigned bytes){
    assert(bytes==2);
    s->tables=(uint64_t)(uintptr_t)calloc(1,16);
    s->cr3=s->tables;
    s->code=malloc(bytes);s->data=calloc(1,NX_MAX);s->stack=NULL;
    assert(s->tables&&s->code&&s->data);
    memcpy(s->code,code,bytes);spaces++;return 1;
}
static void r0_release(DriverSpace *s){
    if(!s->tables)return;
    assert(spaces);spaces--;free(s->code);free(s->data);free((void *)(uintptr_t)s->tables);
    *s=(DriverSpace){0};
}
static NativePciMatch requested;
static NativePciInfo observed;
static uint32_t exact;
static int r0_call(DriverSpace *s,unsigned entry){
    assert(entry==0);
    NativeDriver *r=(NativeDriver *)(s->data+NX_MAIL_OFFSET);
    NativePci *pci=(NativePci *)(r+1);
    assert(!r->magic&&!r->op&&!r->name[0]&&!r->status[0]);
    unsigned mode=s->code[1];
    r->magic=ND_MAGIC;r->abi=ND_ABI;r->profile=s->code[0];
    strcpy(r->name,mode==RENAMED?"v2":"v1");
    if(r->event==ND_IDENTIFY){
        assert(!r->generation&&!r->id&&!r->input);
        assert(pci->match.last==255&&!pci->info.command&&!pci->info.flags);
        if(r->profile==ND_PCI){pci->match=requested;r->value=exact;}
        if(mode==SPECIFIC)r->value=0xa1318086;
        return 0;
    }
    assert(r->generation&&r->id);
    if(r->event==ND_DETACH){assert(!pci->info.flags&&!pci->info.subsystem);detached++;return 0;}
    if(r->event==ND_COMPLETE){
        completed++;
        assert(r->input==r->state[0]);
        if(mode==BAD_COMPLETE)r->op=ND_TRANSFER;
        strcpy(r->status,"Done");return 0;
    }
    assert(r->event==ND_ATTACH||r->event==ND_REQUEST);
    if(mode==REJECT||mode==CRASH)return 1;
    if(r->profile==ND_PCI){
        observed=pci->info;
        // A raw driver can change its own mailbox copy, but the host still
        // refreshes the snapshot from the device for the next request.
        memset(pci,0xff,sizeof(*pci));
    }
    if(mode==WRONG_PROFILE)r->profile=ND_SATA;
    if(r->profile==ND_EDU){r->op=ND_TRANSFER;r->value=++r->state[0];}
    if(mode==BAD_OP)r->op=ND_TRANSFER;
    snprintf(r->status,sizeof r->status,"%u",r->input);
    return 0;
}
#include "drivers/modules/runtime.h"

static const char *load(unsigned slot,unsigned profile,unsigned mode){
    uint8_t code[]={profile,mode};
    return module_load(slot,code,sizeof code,0);
}
static void clean(void){
    assert(!controls&&!spaces&&!ports&&!modules.count&&!modules.waiting&&!modules.locked);
    assert(!timers.head&&!timers.ready&&!module_ready());
    for(unsigned w=0;w<MODULE_WORDS;w++)assert(!modules.ready[w]&&!modules.pending[w]);
    for(unsigned i=0;i<MAX_DEVICES;i++)assert(!modules.owner[i]&&!modules.slot[i]);
}
static void irq(void){
    module_irqs++;
    assert(module_ready());module_service();
}
static void policy(void){
    NativeDriver r={.magic=ND_MAGIC,.abi=ND_ABI,.event=ND_ATTACH,.profile=ND_EDU,
                    .id=1,.class_rev=2,.generation=5,.name="Test",.op=ND_TRANSFER};
#define ACCEPT() module_valid(&r,r.event,r.profile,1,2,5)
    assert(ACCEPT());r.generation++;assert(!ACCEPT());r.generation--;
    r.event=ND_DETACH;assert(!ACCEPT());
    r.op=ND_IDLE;assert(ACCEPT());
    r.event=ND_REQUEST;r.op=77;assert(!ACCEPT());
    r.op=ND_IDLE;r.name[1]=1;assert(!ACCEPT());r.name[1]='e';
    memset(r.status,'x',sizeof r.status);assert(!ACCEPT());
#undef ACCEPT
    NativePciMatch f={.last=255};
    assert(module_filter(ND_EDU,0,f)&&!module_filter(ND_PCI,0,f));
    assert(module_filter(ND_PCI,0x12348086,f)&&!module_filter(ND_PCI,0x1234ffff,f));
    f.mask=0xffff00;f.cls=0x0c0500;
    assert(module_filter(ND_PCI,0,f));
    f.first=256;assert(!module_filter(ND_PCI,0,f));
    f.first=0;f.last=256;assert(!module_filter(ND_PCI,0,f));
    f.last=255;f.cls++;assert(!module_filter(ND_PCI,0,f));
    f.mask=UINT32_MAX;assert(!module_filter(ND_PCI,0,f));
}
static void generic(void){
    device_count=4;
    for(unsigned i=0;i<4;i++)
        devices[i]=(Device){.key=i,.id=0x12348086+i,.class_rev=0x0c050000+(i<<8)+i,.msi=64,.msix=80};
    reserved=devices;
    requested=(NativePciMatch){.cls=0x0c0500,.mask=0xffff00,.first=0,.last=3};
    config[0]=0x12340007;config[1]=0x800000;config[2]=0x1234abcd;
    reads=0;
    exact=devices[0].id;
    load(0,ND_PCI,GOOD);assert(!reads);clean();
    exact=0;
    devices[1].class_rev|=4;
    load(0,ND_PCI,GOOD);
    Module *a=module_get(1);
    assert(a&&a->device==devices+2&&module_owner(devices+2)==a);
    assert(reads==6&&observed.command==7&&observed.status==0x1234);
    assert(observed.subsystem==config[2]&&observed.flags==(ND_PCI_MSI|ND_PCI_MSIX|ND_PCI_SUBSYSTEM));
    assert(!ports&&!timers.head&&a->image.filter.last==3&&a->image.filter.cls==requested.cls);
    load(0,ND_PCI,GOOD);assert(module_get(2)->device==devices+3);
    // A changed match cannot reassign an existing binding. Even a new
    // image matching the current device cannot request DMA through ND_PCI.
    unsigned gen=a->image.generation;
    exact=devices[3].id;
    load(1,ND_PCI,GOOD);assert(a->image.generation==gen);
    exact=devices[2].id;
    load(1,ND_PCI,BAD_OP);assert(a->image.generation==gen&&!ports);
    load(1,ND_PCI,GOOD);assert(a->image.generation>gen);
    // A bridge has no type-zero subsystem field. A refresh replaces the
    // snapshot, including bytes which guest code deliberately corrupted.
    reads=0;config[1]=0x10000;config[0]=0;
    module_run(1);
    assert(reads==5&&!observed.command&&!observed.status&&!observed.subsystem);
    assert(observed.flags==(ND_PCI_MSI|ND_PCI_MSIX));
    absent_at=reads+5;
    module_run(1);assert(!module_get(1)&&module_get(2));
    reserved=devices+3;reads=0;absent_at=0;
    module_run(2);assert(!reads);clean();
    reserved=NULL;exact=0;
    requested=(NativePciMatch){.last=255};
    load(0,ND_PCI,GOOD);assert(!reads);clean();
}
static void failed_bind(void){
    device_count=1;devices[0]=(Device){.id=0x11e81234,.assigned=1};
    unsigned was=detached;
    deny=1;assert(!strcmp(load(0,ND_EDU,GOOD),"No DMA isolation."));clean();
    deny=2;load(0,ND_EDU,GOOD);
    Module *m=module_get(1);
    assert(m&&m->draining&&m->quarantined&&!m->attached&&module_shutdown()<0);
    assert(ports==1&&spaces==1&&module_owner(devices)==m);
    deny=0;load(0,ND_EDU,GOOD);assert(modules.count==1);
    m->port.uncertain=0;module_unload(1);assert(detached==was);clean();
}
static void sensors(void){
    device_count=2;
    devices[0]=(Device){.id=0xa2b18086,.class_rev=0x11800000,.assigned=1,
                        .bar={0x100000},.length={12}};
    devices[1]=(Device){.key=1,.id=0x29228086,.class_rev=0x01060101,.assigned=1,
                        .bar={[5]=0x200000},.length={[5]=16}};
    regs[0]=185;regs[1]=0x80000000;regs[2]=1;regs[3]=0x3f;
    load(0,ND_PCH,SPECIFIC);clean();
    load(0,ND_PCH,GOOD);load(0,ND_SATA,GOOD);
    Module *p=module_get(1);
    assert(p&&module_get(2)&&!strcmp(p->image.status,"185"));
    assert(!strcmp(module_get(2)->image.status,"63"));
    assert(!module_get(0)&&!module_get(MAX_DEVICES+1)&&!ports);
    unsigned generation=p->image.generation;
    load(0,ND_PCH,GOOD);load(1,ND_SATA,GOOD);load(1,ND_PCH,SPECIFIC);
    for(unsigned mode=REJECT;mode<=CRASH;mode++){
        if(mode==BAD_COMPLETE)continue;
        load(1,ND_PCH,mode);
        assert(module_get(1)==p&&p->image.generation==generation);
        assert(controls==2&&spaces==2&&!detached&&!ports);
    }
    load(1,ND_PCH,RENAMED);
    assert(!strcmp(p->image.name,"v2")&&p->image.generation>generation&&detached==1);
    regs[0]=123;module_run(1);assert(!strcmp(p->image.status,"123"));
    regs[2]=0;module_run(1);assert(!module_get(1)&&module_get(2));
    module_list();assert(lines>=2);
    module_unload(2);clean();
}
static void lifecycle(void){
    device_count=1;devices[0]=(Device){.id=0x11e81234,.assigned=1};
    PciInfo info={0};
    assert(!module_inventory(0,&info));
    load(0,ND_EDU,GOOD);
    Module *m=module_get(1);
    assert(m&&module_inventory(0,&info)&&info.status==DEVICE_RUNNING&&info.irq);
    unsigned gen=info.generation;
    assert(modules.waiting==1&&ports==1&&timers.head==&m->alarm);
    load(1,ND_EDU,RENAMED);module_run(1);irq();
    assert(module_get(1)==m&&m->image.generation==gen&&!completed&&!module_ready());
    m->port.done=1;irq();
    assert(completed==1&&!timers.head&&module_inventory(0,&info)&&info.status==DEVICE_READY);
    load(1,ND_EDU,RENAMED);
    assert(m->image.generation>gen&&m->port.busy&&ports==1);
    module_unload(1);
    assert(module_inventory(0,&info)&&info.status==DEVICE_DRAINING);
    m->port.done=1;irq();
    assert(completed==1&&!module_inventory(0,&info));clean();
    load(0,ND_EDU,BAD_COMPLETE);module_get(1)->port.done=1;irq();clean();
    // A deadline alone is no proof of DMA quiescence. Late completion
    // does not resurrect the callback. Only confirmed unload frees memory.
    load(0,ND_EDU,GOOD);m=module_get(1);
    now=m->alarm.due;
    assert(queue_take(&timers,now));queue_run(&timers,ordered_time);
    assert(module_ready());module_service();
    assert(module_inventory(0,&info)&&info.status==DEVICE_FAILED&&m->quarantined);
    assert(!modules.waiting&&controls==1&&spaces==1&&ports==1&&module_shutdown()<0);
    unsigned done=completed;
    module_run(1);load(0,ND_EDU,GOOD);assert(controls==1);
    m->port.done=1;module_irqs++;
    assert(!module_ready());module_unload(1);assert(completed==done);clean();
    load(0,ND_EDU,GOOD);m=module_get(1);
    power_pending=1;
    assert(!module_shutdown()&&m->draining&&module_get(1)==m);
    m->port.done=1;irq();
    assert(module_shutdown()==1&&completed==done);
    power_pending=0;clean();
    // IRQ wins dispatch while the due alarm is still in the timer queue.
    load(0,ND_EDU,GOOD);m=module_get(1);
    now=m->alarm.due;m->port.done=1;
    irq();assert(completed==done);clean();
}
static void shared_irq(void){
    // Slots straddle two pending words. An unrelated IRQ does not retire
    // either channel, and an early slot cannot starve a later completion.
    device_count=65;
    for(unsigned i=0;i<device_count;i++){
        devices[i]=(Device){.key=64-i,.id=0x11e81234,.assigned=1};
        load(0,ND_EDU,GOOD);
    }
    unsigned prior=completed;
    module_get(65)->port.done=1;
    irq();
    for(unsigned i=1;i<65;i++){assert(module_ready());module_service();}
    assert(completed==prior+1&&!module_ready()&&modules.waiting==64);
    for(unsigned i=1;i<=65;i++){
        module_get(i)->port.done=1;module_unload(i);
    }
    clean();
}
int main(void){
    policy();sensors();generic();failed_bind();lifecycle();shared_irq();
    puts("PASS declarative PCI matching, protected ownership, metadata refresh and failed DMA bind retention");
    puts("PASS NRD1 owner selection, failed replacement, IRQ fanout, expiry quarantine, late completion and shutdown");
}
