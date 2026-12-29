// Synthetic PCI config space, MMIO and DMA. The test runner links host
// binaries without PIE so the static page also fits the EDU 28-bit mask.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum {VECTOR_MODULE=0xe8};
typedef struct {
    uint32_t key,id,class_rev,bar[6],length[6],assigned,msi,msix;
} Device;
static Device dev={.key=0x80003000,.id=0x11e81234,.class_rev=0x00ff0010,
                   .bar={0xc0000000},.length={1<<20},.assigned=1,.msi=0x40};
static _Alignas(4096) uint32_t page[1024];
static _Alignas(8) uint32_t mm[40];
static uint32_t cfg[64],initial[64],stored;
static unsigned fail_vector,high,owned,stuck;
static uint32_t pci_read(uint32_t key,unsigned off){
    assert(key==dev.key&&off<256);
    return cfg[off/4];
}
static void pci_write32(uint32_t key,unsigned off,uint32_t val){
    assert(key==dev.key&&off<256&&!(off&3));cfg[off/4]=val;
}
static void pci_write16(uint32_t key,unsigned off,uint16_t val){
    unsigned shift=(off&2)*8;
    uint32_t old=pci_read(key,off);
    pci_write32(key,off&~3,(old&~(65535u<<shift))|((uint32_t)val<<shift));
}
static int device_vector(Device *d,unsigned v){
    assert(d==&dev&&v==VECTOR_MODULE&&(cfg[1]&6)==6);
    cfg[17]=0xfee00000;cfg[18]=0;cfg[19]=v;cfg[16]|=1u<<16;
    return !fail_vector;
}
static volatile uint8_t *device_mapping(Device *d,unsigned bar,unsigned bytes,int enable){
    assert(d==&dev&&!bar&&bytes==1<<20&&enable);
    cfg[1]|=2;
    return (volatile uint8_t *)mm;
}
static uint32_t mm32(volatile uint8_t *p,unsigned off){
    assert(p==(volatile uint8_t *)mm&&off<sizeof mm);
    if(off==4)return ~mm[1];
    if(off==0x24){if(!stuck)mm[9]&=~mm[25];mm[25]=0;}
    return mm[off/4];
}
static uint64_t pages_get(unsigned n,int dma32){
    assert(n==1&&dma32&&!owned);
    owned=1;
    return high?(1u<<28):(uintptr_t)page;
}
static int pages_put(uint64_t base){
    assert(owned&&base==(high?(1u<<28):(uintptr_t)page));
    owned=0;return 1;
}
static int cache_dma(const void *base,uint64_t size){
    return (uintptr_t)base==(high?(1u<<28):(uintptr_t)page)&&size==4096;
}
#include "drivers/modules/edu.h"

static void complete(EduPort *p){
    volatile uint64_t *dma=edu_dma(p);
    assert(owned&&dma[2]==4&&!mm[9]);
    if(p->phase==EDU_OUT){
        assert(dma[0]==(uintptr_t)page&&dma[1]==EDU_RAM&&dma[3]==5);
        stored=page[0];
    }else{
        assert(p->phase==EDU_IN&&dma[0]==EDU_RAM&&dma[1]==(uintptr_t)(page+1)&&dma[3]==7);
        page[1]=stored;
    }
    dma[3]&=~1ULL;
    mm[9]=EDU_IRQ;
}
static void clean(EduPort *p){
    assert(!p->dev&&!owned&&!mm[9]&&!memcmp(cfg,initial,sizeof cfg));
}
int main(void){
    EduPort p={0},other={0};
    uint32_t v=0;
    cfg[0]=dev.id;cfg[1]=0x00100001;cfg[2]=dev.class_rev;cfg[4]=dev.bar[0];
    cfg[16]=0x00800005;cfg[17]=123;cfg[18]=456;cfg[19]=789;
    memcpy(initial,cfg,sizeof cfg);
    assert(edu_available(&dev)&&!edu_available(NULL));
    Device bad=dev;bad.length[0]--;assert(!edu_available(&bad));
    bad=dev;bad.class_rev++;assert(!edu_available(&bad));
    assert(!edu_bind(&p,&dev));clean(&p);
    mm[0]=0x010000ed;
    high=1;assert(!edu_bind(&p,&dev));clean(&p);high=0;
    fail_vector=1;assert(!edu_bind(&p,&dev));clean(&p);fail_vector=0;
    assert(edu_bind(&p,&dev)&&!edu_bind(&other,&dev));
    assert(edu_invert(&p,31,&v)&&v==~31u);
    assert(edu_submit(&p,42)&&!edu_submit(&p,99)&&!edu_complete(&p,&v));
    complete(&p);
    assert(!edu_complete(&p,&v)&&!mm[9]&&v==~31u);
    complete(&p);
    assert(edu_complete(&p,&v)==1&&v==42&&edu_unbind(&p)==1);clean(&p);

    // Cancel on both sides of the turnaround. Nothing can reuse the page
    // until the controller is idle and the latched completion is cleared.
    for(unsigned phase=EDU_OUT;phase<=EDU_IN;phase++){
        assert(edu_bind(&p,&dev)&&edu_submit(&p,0xabcdef01));
        if(phase==EDU_IN){complete(&p);assert(!edu_complete(&p,&v));}
        assert(!edu_unbind(&p)&&owned&&!edu_submit(&p,99)&&!edu_invert(&p,0,&v));
        assert(edu_complete(&p,&v)<0&&v==42);
        complete(&p);
        cfg[0]=0xffffffff;
        assert(edu_unbind(&p)<0&&owned);
        cfg[0]=dev.id;
        stuck=1;assert(edu_unbind(&p)<0&&owned);stuck=0;
        assert(edu_unbind(&p)==1&&edu_unbind(&p)==1);clean(&p);
    }
    puts("PASS PCI EDU identity, DMA bounds, MSI rollback, two-phase transfer, drain and quarantine");
}
