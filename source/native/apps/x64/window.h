// Installed Store windows run as trusted ring-0 code in cloned kernel address
// spaces. Lazily allocate one space for each open window. Keep it until close,
// including if the user removes or updates the package in the meantime.
#include "ring0.h"
static NxSpace nx_windows[ELAPSED_SLOTS];
static uint8_t *elapsed_page(unsigned slot){
    NxSpace *s=nx_windows+slot;
    if(s->tables||!nx_allocate(s,NX_SMALL,NULL,0,0))return NULL;
    return s->code;
}
static unsigned elapsed_memory(void){
    unsigned bytes=0;
    for(unsigned i=0;i<ELAPSED_SLOTS;i++)
        if(nx_windows[i].tables)bytes+=NX_PAGES(NX_SMALL)*4096;
    return bytes;
}

// ABI 1.0 passes checked service callbacks directly. Keep the fixed data
// offsets and let the window own its zero-initialized state until close.
typedef struct {
    NativeServices api;
    NativeEvent event;
    NativeInstance self;
    _Alignas(16) uint8_t state[APP_STATE];
} NxMail;
_Static_assert(offsetof(NxMail,event)==40&&offsetof(NxMail,state)==80,"window ABI");
static int nx_window_call(unsigned slot,const NativeServices *api,NativeInstance self,
                          const NativeEvent *event){
    NxSpace *s=nx_windows+slot;
    if(!s->tables||nx_busy)return N_UNAVAILABLE;
    NxMail *m=(NxMail *)s->data;
    m->api=*api;m->event=*event;m->self=self;
    return nx_invoke(s,0,NX_DATA,self,NX_DATA+offsetof(NxMail,state),NX_DATA+offsetof(NxMail,event));
}
