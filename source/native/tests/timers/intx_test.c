// Synthetic MP configuration, no PCI ports or physical MMIO.
#include <assert.h>
#include <stdio.h>
#include <efi.h>
#include <efilib.h>
#include "network/wire.h"
#include "filesystem/volume.h"
#include "platform/acpi.h"
#include "platform/pci_pin.h"
#include "core/interrupts/vectors.h"
#include "core/interrupts/pci_modes.h"
#include "core/interrupts/intx_source.h"
#include "core/cpu/page.h"

typedef struct {UINT32 key,id;} Device;
typedef struct {int complete,msi,msix;} PciCaps;
static Device devices[]={{0x80021800,1},{0x80022000,2}};
static unsigned device_count=2;
static struct {int allows;} dma_guard;
static struct {int pci_incomplete;} hardware;
static UINT32 cfg[2][16],regs[256];
static _Alignas(8) UINT32 worker[256],*speed_pages[]={worker};
static int worker_online(unsigned k){return k==1;}
static int worker_identified(volatile UINT32 *p){return p==worker;}
static struct {unsigned b;} bsp;
#define cpu_leaf(a,b) bsp
static UINT32 pci_read(UINT32 key,unsigned off){return cfg[key==devices[1].key][off/4];}
static void pci_write16(UINT32 key,unsigned off,UINT16 v){cfg[key==devices[1].key][off/4]=v;}
static PciCaps pci_caps(UINT32 key){(void)key;return (PciCaps){.complete=1};}
enum {MT_UC,mapping_types};
static int span_type(int m,UINT32 base,unsigned len){
    assert(m==mapping_types&&base==0xfec00000&&len==4096);return MT_UC;
}
#define pin_read(io,r) (regs[r])
#define pin_write(io,r,v) ((regs[r]=(v)),1)
#include "core/interrupts/intx.h"

static void shared(UINT8 *table){
    IntxSource a={0},b={0};
    volatile UINT64 rx=0,usb=0;
    volatile UINT32 cause=1,mask=1,iman=2;
    mp_table=table;
    cfg[0][0]=1;cfg[1][0]=2;
    cfg[0][15]=2<<8;cfg[1][15]=1<<8;
    cfg[0][1]=0x406;cfg[1][1]=6;
    regs[1]=23<<16;regs[50]=regs[52]=PIN_MASK;
    worker[AP_ID/4]=7;
    assert(!intx_claim(devices,&a,0,&rx,&cause,&mask)); // unmanaged live peer
    cfg[1][1]|=0x400;
    assert(intx_claim(devices,&a,0,&rx,&cause,&mask)==IRQ_INTX&&intx_enable(&a));
    assert(!intx_claim(devices+1,&b,1,&usb,&iman,&iman)); // different owner
    assert(intx_claim(devices+1,&b,0,&usb,&iman,&iman)==IRQ_INTX&&intx_enable(&b));
    assert(intx_dispatch(intx_bsp)&&rx==1&&!usb&&!mask&&iman==2);
    assert(!intx_dispatch(intx_bsp)); // already masked
    mask=1;iman=3;
    assert(intx_dispatch(intx_bsp)&&rx==2&&usb==1&&!mask&&!iman);
    cfg[0][0]=~0u;
    assert(intx_release(&a)&&regs[50]==PIN_LOW);
    mask=1;iman=3;
    assert(intx_dispatch(intx_bsp)&&usb==2&&rx==2&&mask);
    assert(intx_release(&b)&&regs[50]==PIN_MASK&&!intx_dispatch(intx_bsp));
    assert(intx_claim(devices+1,&b,0,&usb,&iman,&iman)&&intx_enable(&b));
    assert(intx_bsp==&b&&b.next==&a&&!a.next);
    assert(intx_release(&b));
    table[75]=18;cfg[0][0]=1;cfg[0][1]=0x406;
    IntxSource remote={0};
    assert(intx_claim(devices,&remote,1,&rx,&cause,&mask)&&intx_enable(&remote));
    assert(regs[51]==7u<<24&&regs[50]==PIN_LOW);
    assert(!intx_dispatch(intx_bsp)&&intx_dispatch(*(IntxSource **)(worker+AP_INTX_HEAD/4)));
    remote.active=2;
    assert(!intx_release(&remote)&&remote.io&&regs[50]==PIN_LOW);
    remote.active=1;
    assert(rx==3&&intx_release(&remote)&&regs[50]==PIN_MASK&&!regs[51]);
    intx_bsp=NULL;
}

int main(void){
    UINT8 t[76]={[4]=68,[34]=3,
        [44]=1,2,'P','C','I',' ',' ',' ',
        [52]=2,3,0x20,1,0,0,0xc0,0xfe,
        [60]=3,0,15,0,2,13,3,17,
        [68]=3,0,15,0,2,16,3,17};
    unsigned input=0,key=0x80021800;
    assert(pin_target(t,key,2,&input)==0xfec00000&&input==17);
    assert(!pin_target(t,key,0,&input)&&!pin_target(t,key,1,&input));
    assert(!pin_target(t,key+65536,2,&input));
    t[4]=76;t[34]=4;
    assert(pin_target(t,key,2,&input)==0xfec00000&&input==17);
    t[70]=5;assert(!pin_target(t,key,2,&input));
    t[70]=15;t[72]=0;assert(!pin_target(t,key,2,&input));
    t[72]=2;shared(t);
    t[75]=18;
    assert(pin_target(t,key,2,&input)==0xfec00000);
    t[62]=5;assert(!pin_target(t,key,2,&input)); // active high, edge-triggered
    t[62]=0;t[55]=0;assert(!pin_target(t,key,2,&input));
    t[55]=1;t[34]=3;assert(!pin_target(t,key,2,&input));
    t[34]=4;t[4]=75;assert(!pin_target(t,key,2,&input));
    puts("PASS INTx shared sources, pending mask, peer removal, last restore, core ownership and invalid maps");
}
