// In-memory xHCI events. Inject independent work while a caller is parked.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "native.c"

static XTrb events[256],commands[256],rx[256],tx[256];
static UINT32 regs[16],db[4];
static UINT8 data[4096],input[4096];
static XHost hc;
static XSlot disk,peer,*slots[2];
static unsigned pass;
// The fixture calls queued entries on the test stack. No task may switch
// stacks while the initial inventory is being built.
void io_switch(uint64_t **saved){(void)saved;assert(0);}

static void setup(void){
    for(unsigned i=0;i<256;i++)events[i][3]=0;
    hc=(XHost){.state=X_RUNNING,.cycle=1,.events=events,.intr=(void*)regs,
               .db=(void*)db,.used=2,.slots_used=slots,.command={commands,0,1}};
    xhosts=&hc;xhost_count=1;
    slots[0]=&disk;slots[1]=&peer;
    disk=(XSlot){.host=&hc,.slot=1,.port=1,.ready=1,.cls=USB_STORAGE,
                 .capacity=8192,.sector_size=512,.writable=1,.data=data,.input=input,
                 .rx={rx,0,1},.tx={tx,0,1},.in=3,.out=4};
    peer=(XSlot){.host=&hc,.slot=2,.port=2,.ready=1};
    pass=io_again=0;
    assert(usb_idle());
}
static void event(unsigned n,UINT64 ptr,unsigned type,unsigned slot,unsigned status){
    volatile UINT32 *p=hc.events[hc.head+n];
    p[0]=ptr;p[1]=ptr>>32;p[2]=status;p[3]=(slot<<24)|(type<<10)|1;
}
static int resume(IoRequest *r){
    assert(!r->owner&&r->step==probe_step);
    Engine e={ticks(),r->cap};
    return io_resume(r,&e);
}
static int nested(IoRequest *r){
    assert(!usb_idle());
    if(!pass++){
        unsigned id=0;
        assert(xcmd(&hc,9,0,0,&id)&&id==7);
        assert(hc.waits&&!hc.waits->next);
    }else{
        assert(pass==2&&hc.waits->next&&io_locked(&hc.command_lock));
        event(0,0x120,33,1,1u<<24); // Same address, wrong event type.
        event(1,0x120,32,1,(13u<<24)|7);
        event(2,(UINTN)commands[0],33,7,1u<<24);
        usb_progress(NULL);
        assert(hc.head==3&&io_again);
    }
    return resume(r);
}
static int bot(IoRequest *r){
    XWait *w=hc.waits;
    assert(w&&w->device==&disk&&disk.users==1&&io_locked(&disk.serial));
    unsigned index=pass++%3;
    if(!index){
        assert(!memcmp(data,"USBC",4)&&data[15]==0x28&&data[4]==disk.tag);
        assert(data[22]==0&&data[23]==(disk.tag==1?8:1));
    }else if(index==1)memset(data,disk.tag,4096);
    else{
        UINT8 *csw=input+3840;
        memset(csw,0,13);memcpy(csw,"USBS",4);csw[4]=disk.tag;
    }
    event(0,w->target->target,32,1,1u<<24);
    usb_progress(NULL);
    return resume(r);
}
static int removed(IoRequest *r){
    XWait *w=hc.waits;
    assert(w&&w->device==&disk&&disk.users==1);
    retire_branch(&hc,1,0);
    assert(!xpin(&disk)&&!xpick(&hc,ticks())&&!hc.due);
    peer.probe_due=1;
    assert(xpick(&hc,ticks())==2);
    peer.probe_due=0;hc.due=0;
    event(0,w->target->target,32,1,1u<<24);
    usb_progress(NULL);
    return resume(r);
}
static int timeout(IoRequest *r){
    Engine e={((ProbeWait *)r->ctx)->end,r->cap};
    return io_resume(r,&e);
}
int ws_usb_mount(unsigned i){
    assert(!i&&!usb_disk[i]&&usb_capacity(i)==16);
    executing=NULL;
    assert(!usb_capacity(i)&&!usb_can_write(i));
    executing=&hc.task;
    return 1;
}
void ws_usb_remove(unsigned i){(void)i;assert(0);}
int ws_usb_eject(unsigned i){
    assert(!usb_eject(i)&&disk.users==1&&!io_locked(&disk.serial));
    retire_branch(&hc,1,0);
    assert(!xpick(&hc,ticks()));
    return 1;
}
static void drives(void){
    XHost hosts[2]={hc,{0}};
    peer.host=hosts+1;
    hosts[0].used=1;
    xhosts=hosts;xhost_count=2;
    disk.storage_probe=1;
    assert(xmount_index(&peer)==1);
    disk.retiring=1;
    assert(!xmount_index(&peer));
    usb_mounting[0]=&disk;
    assert(xmount_index(&peer)==1);
    usb_mounting[0]=NULL;
    setup();
}
static void startup(void){
    static UINT8 pages[(2*IO_STACK_PAGES+1)*4096] __attribute__((aligned(4096)));
    assert(pages_add((UINTN)pages,sizeof pages/4096));
    xhost_count=0;xhosts=NULL;
    devices[0].class_rev=devices[2].class_rev=0x0c033000;
    device_count=3;
    usb_online();
    assert(xhost_count==2&&usb_starting==2&&!usb_idle()&&io_work==&xhosts->task.work);
    for(unsigned i=0;i<2;i++){
        XHost *c=xhosts+i;
        assert(c->state==1&&c->dev==devices+2*i&&c->task.run&&!c->events);
        assert(!io_take(&c->task.work));
        executing=&c->task;
        c->task.run(); // Missing BAR fails before touching PCI or MMIO.
        c->task.run=NULL;
        executing=NULL;
        assert(usb_starting==1-i&&!c->events);
    }
    assert(!io_work&&usb_idle());
}
int main(void){
    hz=3000000000ULL;
    setup();io_park=nested;
    unsigned left=0;
    assert(xtransfer(&disk,0x120,&left,hz)==13&&left==7&&pass==2&&usb_idle());
    drives();io_park=bot;executing=&hc.task;
    xmount(&disk);
    executing=NULL;
    UINT8 dst[9*512];
    assert(usb_disk[0]==&disk&&!usb_mounting[0]&&usb_blocks(0,0,9,dst));
    assert(usb_idle()&&!io_locked(&disk.serial)&&pass==6);
    for(unsigned i=0;i<sizeof dst;i++)assert(dst[i]==1+i/4096);
    io_park=removed;
    assert(!usb_blocks(0,0,1,dst)&&!usb_blocks(0,0,1,dst)&&disk.tag==3);
    assert(usb_idle()&&hc.due&&xpick(&hc,ticks())==1&&!peer.retiring);
    setup();
    assert(!usb_eject(0)&&usb_disk[0]==&disk&&usb_idle()&&hc.due);
    usb_disk[0]=NULL;
    setup();io_park=timeout;
    assert(!xcommit_endpoints(&disk)&&hc.command_fault&&disk.retiring);
    assert(!xcmd(&hc,10,1,0,NULL)&&hc.command.tail==1&&usb_idle());
    startup();
    puts("PASS xHCI queued startup, completion routing, parked BOT transfers, private mount, removal and quarantine");
}
