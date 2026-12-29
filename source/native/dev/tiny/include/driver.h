// NRD1. Only this private value mailbox crosses the driver boundary.
#ifndef NATIVE_NRD1_H
#define NATIVE_NRD1_H
enum { ND_MAGIC=0x3144524e, ND_ABI=1 };
enum { ND_IDENTIFY, ND_ATTACH, ND_REQUEST, ND_COMPLETE, ND_DETACH };
enum { ND_EDU=1, ND_PCH, ND_SATA };
enum { ND_IDLE, ND_TRANSFER };
typedef struct {
    unsigned magic, abi, event, profile, id, class_rev, generation, input, op, value, state[8];
    char name[25], status[65];
} NativeDriver;
#define ND_MAIL ((volatile NativeDriver *)0x42fe00)
#define driver_state (ND_MAIL->state)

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
static inline void driver_status(const char *text){
    driver_copy(ND_MAIL->status,text,64);
}
static inline void driver_transfer(unsigned value){
    ND_MAIL->value=value;
    ND_MAIL->op=ND_TRANSFER;
}
#endif
