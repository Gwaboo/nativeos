#include "usb_bot.h"
#include "storage_probe.h"
extern void ws_usb_remove(unsigned);
extern int ws_usb_mount(unsigned);
static XSlot *usb_disk[X_MOUNTS];
extern unsigned usb_writable(unsigned);
extern const char *usb_readonly_reason(unsigned);
extern int ws_usb_eject(unsigned);
uint32_t usb_capacity(unsigned i){
    return i<X_MOUNTS&&usb_disk[i]?usb_disk[i]->capacity/512:0;
}
int usb_can_write(unsigned i){
    return i<X_MOUNTS&&usb_disk[i]&&usb_disk[i]->writable&&!usb_disk[i]->retiring;
}
int usb_flush(unsigned i){
    if(!usb_can_write(i))return 0;
    XSlot *s=usb_disk[i];
    if(s->cache==2)return 1; // The drive explicitly reported WCE=0.
    int rc=bot_request(s,0x35,0,0,NULL);
    if(!rc)bot_sense(s);
    return rc==1;
}
// Fixed LUN and bounded READ/WRITE(10) transfers.
// DMA stays in the device's own page until the tag and residue are checked.
static int usb_transfer(unsigned drive,UINT32 sector,unsigned count,UINT8 *dst,int wr){
    XSlot *s=drive<X_MOUNTS?usb_disk[drive]:NULL;
    if(!s||s->retiring||!s->ready||s->sector_size!=512||!count||
       (UINT64)sector+count>s->capacity/512)return 0;
    while(count){
        unsigned n=count>8?8:count;
        UINT64 start=wr?ticks():0;
        int rc=bot_request(s,wr?0x2a:0x28,sector,n*512,dst);
        if(rc!=1){
            s->failed_phase=s->phase;
            s->failed_io=wr?2:1;s->failed_lba=sector;s->failed_result=rc?2:1;
            if(!rc)bot_sense(s);
            return 0;
        }
        if(wr){
            s->writes++;
            unsigned elapsed=(ticks()-start)/(hz/1000);
            if(elapsed>s->slowest)s->slowest=elapsed;
        }
        sector+=n;count-=n;dst+=n*512;
    }
    return 1;
}
int usb_blocks(unsigned i,uint32_t s,unsigned n,uint8_t *b){return usb_transfer(i,s,n,b,0);}
int usb_store(unsigned i,uint32_t s,unsigned n,const uint8_t *b){
    return usb_can_write(i)&&usb_transfer(i,s,n,(uint8_t*)b,1);
}
static int usb_eject(unsigned i){
    if(i>=X_MOUNTS||!usb_disk[i]||!ws_usb_eject(i))return 0;
    usb_disk[i]->ejected=1;
    usb_disk[i]=NULL;usb_revision++;
    return 1;
}
static void xmount(XSlot *s){
    if(s->retiring||s->cls!=USB_STORAGE||s->sector_size!=512||!s->ready)return;
    for(unsigned i=0;i<X_MOUNTS;i++)if(!usb_disk[i]){
        usb_disk[i]=s;
        if(!ws_usb_mount(i))usb_disk[i]=NULL;
        return;
    }
}
static int xstorage_bind(XSlot *s,UsbInterface f,unsigned cfg){
    if(!xring(&s->rx)||!xring(&s->tx))return 0;
    xcontext(s,0,0);
    xendpoint(s,&s->rx,f.in,X_BULK_IN,f.bytes,0);
    xendpoint(s,&s->tx,f.out,X_BULK_OUT,f.out_bytes,0);
    if(!xcommit_endpoints(s)||!xctrl(s,0x900,cfg,0,0))return 0;
    if(!s->retiring)s->probe_due=ticks()+ticks_ms(50);
    return 0; // Capacity and write policy are still pending.
}
