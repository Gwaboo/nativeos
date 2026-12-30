// NRD1. Only this private value mailbox crosses the driver boundary.
#ifndef NATIVE_NRD1_H
#define NATIVE_NRD1_H
enum { ND_MAGIC=0x3144524e, ND_ABI=1 };
// Event 3 was ND_COMPLETE. Never reuse it for a different NRD1 event.
enum { ND_IDENTIFY, ND_ATTACH, ND_REQUEST, ND_DETACH=4 };
enum { ND_EDU=1, ND_PCH, ND_SATA, ND_PCI };
enum { ND_IDLE };
typedef struct {
    unsigned magic, abi, event, profile, id, class_rev, generation, input, op, value, state[8];
    char name[25], status[65];
} NativeDriver;
extern volatile unsigned char __nx_mail[];
#define ND_MAIL ((volatile NativeDriver *)__nx_mail)
#define driver_state (ND_MAIL->state)
// Optional extension immediately after the original 164-byte NRD1 mailbox.
// ND_PCI receives a read-only standard-field snapshot. ND_EDU receives the
// matched function address, BAR0 location/length and the physical address of
// the 4 KiB scratch page mapped at ND_SCRATCH. The driver owns the EDU BAR
// and performs its own transfers.
typedef struct {unsigned cls, mask, first, last;} NativePciMatch;
enum { ND_PCI_MSI=1, ND_PCI_MSIX=2, ND_PCI_SUBSYSTEM=4 };
typedef struct {
    unsigned command, status, subsystem, flags;
    unsigned address, bar_lo, bar_hi, bar_len, dma_lo, dma_hi;
} NativePciInfo;
typedef struct {NativePciMatch match; NativePciInfo info;} NativePci;
#define ND_PCI_DATA ((volatile NativePci *)(ND_MAIL+1))
extern volatile unsigned __nx_scratch[];
#define ND_SCRATCH __nx_scratch

static inline unsigned driver_event(void){return ND_MAIL->event;}
static inline unsigned driver_input(void){return ND_MAIL->input;}
static inline void driver_copy(volatile char *dst,const char *text,unsigned limit){
    unsigned i=0;
    while(text&&i<limit&&text[i]){
        unsigned c=(unsigned char)text[i];
        dst[i++]=c>=32&&c<=126?c:' ';
    }
    dst[i]=0;
}
static inline void driver_bind(unsigned profile,const char *name){
    ND_MAIL->magic=ND_MAGIC;
    ND_MAIL->abi=ND_ABI;
    ND_MAIL->profile=profile;
    ND_MAIL->op=ND_IDLE;
    ND_MAIL->value=0;
    ND_MAIL->status[0]=0;
    driver_copy(ND_MAIL->name,name,24);
}
// Optional exact PCI match on identification. This can only narrow the
// chosen profile. Subsequent events use value for the transfer payload.
static inline void driver_match(unsigned vendor,unsigned device){
    if(driver_event()==ND_IDENTIFY)
        ND_MAIL->value=(vendor&0xffffu)|(device<<16);
}
static inline void driver_pci_class(unsigned cls,unsigned mask){
    if(driver_event()==ND_IDENTIFY){
        ND_PCI_DATA->match.cls=cls;
        ND_PCI_DATA->match.mask=mask;
    }
}
static inline void driver_pci_revision(unsigned first,unsigned last){
    if(driver_event()==ND_IDENTIFY){
        ND_PCI_DATA->match.first=first;
        ND_PCI_DATA->match.last=last;
    }
}
static inline unsigned driver_pci_vendor(void){return ND_MAIL->id&65535u;}
static inline unsigned driver_pci_device(void){return ND_MAIL->id>>16;}
static inline unsigned driver_pci_rev(void){return ND_MAIL->class_rev&255u;}
static inline const volatile NativePciInfo *driver_pci_info(void){return &ND_PCI_DATA->info;}
static inline void driver_status(const char *text){
    driver_copy(ND_MAIL->status,text,64);
}
#endif
