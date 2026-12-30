// Host-owned QEMU EDU transport (https://www.qemu.org/docs/master/specs/edu.html).
// The mediated NRD1 path requests an inversion or a one-word loopback and
// does not expose a transfer size, DMA address, PCI register or MMIO offset.
#ifndef NATIVE_MODULE_EDU_H
#define NATIVE_MODULE_EDU_H
#include <stddef.h>
#include <stdint.h>
#include "core/dma.h"

enum {
    EDU_BAR_BYTES=1<<20, EDU_RAM=0x40000,
    EDU_MSI_OFF=0x00800005, EDU_MSI_ON=EDU_MSI_OFF|(1<<16),
    EDU_IRQ=0x100, EDU_RUN=1, EDU_READ=2, EDU_SIGNAL=4,
    EDU_IDLE=0, EDU_OUT=1, EDU_IN=2
};
typedef struct {
    Device *dev;
    volatile uint8_t *regs;
    volatile uint32_t *page;
    uint32_t msi_lo,msi_hi;
    uint16_t command,msi_data;
    uint8_t phase,draining,releasing;
} EduPort;

// Inventory only. QEMU EDU has one 32-bit BAR and a 64-bit MSI capability.
static int edu_available(Device *d){
    return d&&d->id==0x11e81234u&&d->class_rev==0x00ff0010u&&d->assigned&&
        d->msi==0x40&&!d->msix&&d->bar[0]>=EDU_BAR_BYTES&&
        !(d->bar[0]&(EDU_BAR_BYTES-1))&&d->length[0]==EDU_BAR_BYTES;
}
static int edu_present(Device *d){
    return edu_available(d)&&pci_read(d->key,0)==d->id&&
        pci_read(d->key,8)==d->class_rev&&pci_read(d->key,16)==d->bar[0];
}
static int edu_live(EduPort *p){
    Device *d=p->dev;
    return edu_present(d)&&vtd_live(d,(uintptr_t)p->page)&&(pci_read(d->key,4)&6)==6&&
        pci_read(d->key,d->msi)==EDU_MSI_ON&&mm32(p->regs,0)==0x010000ed;
}
static volatile uint64_t *edu_dma(EduPort *p){
    return (volatile uint64_t *)(p->regs+0x80);
}
// Only after hardware confirmed idle, or during rollback before submission.
// Mask the source and revoke bus mastering before changing the MSI target.
static int edu_restore(EduPort *p){
    Device *d=p->dev;
    unsigned key=d->key,m=d->msi;
    pci_write16(key,m+2,EDU_MSI_OFF>>16);
    pci_write16(key,4,(p->command|2)&~4u);
    if((pci_read(key,m)>>16)!=(EDU_MSI_OFF>>16)||(pci_read(key,4)&4))return 0;
    pci_write32(key,m+4,p->msi_lo);
    pci_write32(key,m+8,p->msi_hi);
    pci_write16(key,m+12,p->msi_data);
    pci_write16(key,4,p->command);
    return (uint16_t)pci_read(key,4)==p->command&&
        pci_read(key,m+4)==p->msi_lo&&pci_read(key,m+8)==p->msi_hi&&
        (uint16_t)pci_read(key,m+12)==p->msi_data;
}
// Admission and teardown share this retry point. If the hardware has
// not confirmed revocation, keep both the slot and its exclusive page.
static int edu_release(EduPort *p){
    p->releasing=1;
    if(!edu_present(p->dev)||!edu_restore(p)||!vtd_revoke(p->dev,(uintptr_t)p->page))return -1;
    *p=(EduPort){0};
    return 1;
}
static const char *edu_bind(EduPort *p,Device *d){
    const char *error="PCI device unavailable.";
    if(p->dev||!edu_present(d)||pci_read(d->key,d->msi)!=EDU_MSI_OFF)return error;
    unsigned key=d->key,m=d->msi;
    uint16_t cmd=pci_read(key,4);
    volatile uint8_t *r=device_mapping(d,0,EDU_BAR_BYTES,1);
    if(!r||mm32(r,0)!=0x010000ed||mm32(r,0x20)||mm32(r,0x24)||
       (*(volatile uint64_t *)(r+0x98)&EDU_RUN))goto reject;
    // Leave bus mastering disabled until this requester has an isolated
    // domain. A previous firmware setting cannot outlive the grant.
    cmd&=~4u;
    pci_write16(key,4,cmd|2);
    if((pci_read(key,4)&6)!=2)goto reject;
    uintptr_t base=vtd_grant(d);
    if(!base){error="EDU needs a private VT-d mapping. See dma.";goto reject;}
    *p=(EduPort){.dev=d,.regs=r,.page=(volatile uint32_t *)(uintptr_t)base,
        .command=cmd,.msi_lo=pci_read(key,m+4),
        .msi_hi=pci_read(key,m+8),.msi_data=(uint16_t)pci_read(key,m+12)};
    pci_write16(key,4,cmd|6);
    if(device_vector(d,VECTOR_MODULE)==1&&edu_live(p))return NULL;
    edu_release(p);
    return error;
reject:
    if(edu_present(d)&&(uint16_t)pci_read(key,4)!=cmd)pci_write16(key,4,cmd);
    return error;
}
static int edu_invert(EduPort *p,uint32_t input,uint32_t *output){
    if(!output||p->draining||!edu_live(p))return 0;
    *(volatile uint32_t *)(p->regs+4)=input;
    uint32_t v=mm32(p->regs,4);
    if(v!=~input)return 0;
    *output=v;
    return 1;
}
static void edu_start(EduPort *p,unsigned phase){
    volatile uint64_t *dma=edu_dma(p);
    p->phase=phase;
    dma[0]=phase==EDU_OUT?VTD_IOVA:EDU_RAM;
    dma[1]=phase==EDU_OUT?EDU_RAM:VTD_IOVA+sizeof(uint32_t);
    dma[2]=sizeof(uint32_t);
    dma_release();
    dma[3]=EDU_RUN|EDU_SIGNAL|(phase==EDU_IN?EDU_READ:0);
}
static int edu_submit(EduPort *p,uint32_t input){
    if(p->phase||p->draining||!edu_live(p)||mm32(p->regs,0x24)||
       (edu_dma(p)[3]&EDU_RUN))return 0;
    p->page[0]=input;
    p->page[1]=~input;
    edu_start(p,EDU_OUT);
    return 1;
}
static int edu_ack(EduPort *p){
    if(mm32(p->regs,0x24)!=EDU_IRQ)return 0;
    *(volatile uint32_t *)(p->regs+0x64)=EDU_IRQ;
    return !mm32(p->regs,0x24);
}
// An MSI is a wakeup, not proof of completion. Re-check this function's
// registers even when multiple devices use the same APIC vector.
static int edu_complete(EduPort *p,uint32_t *output){
    if(!p->phase||p->draining||!output||!edu_live(p))return -1;
    uint64_t cmd=edu_dma(p)[3];
    if(cmd&EDU_RUN)return 0;
    if(cmd!=(unsigned)(EDU_SIGNAL|(p->phase==EDU_IN?EDU_READ:0))||!edu_ack(p))return -1;
    if(p->phase==EDU_OUT){
        edu_start(p,EDU_IN);
        return 0;
    }
    p->phase=EDU_IDLE;
    dma_acquire();
    uint32_t word=p->page[1];
    if(word!=p->page[0])return -1;
    *output=word;
    return 1;
}
// A stop during the outbound phase consumes its completion without posting
// the inbound phase. A timeout never implies ownership of a DMA page.
static int edu_unbind(EduPort *p){
    if(!p->dev)return 1;
    p->draining=1;
    if(p->releasing)return edu_release(p);
    if(!edu_live(p))return -1;
    if(edu_dma(p)[3]&EDU_RUN)return 0;
    if(p->phase&&!edu_ack(p))return -1;
    if(mm32(p->regs,0x24))return -1;
    return edu_release(p);
}
#endif
