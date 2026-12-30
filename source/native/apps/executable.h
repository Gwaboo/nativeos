// Installed Store windows run as trusted ring-0 code in cloned kernel address
// spaces. Lazily allocate one space for each open window. Keep it until close,
// including if the user removes or updates the package in the meantime.
#include "x64/address.h"
static NxSpace nx_windows[ELAPSED_SLOTS];
static int nx_allocate(NxSpace *s,unsigned span,unsigned bytes);
static void nx_release(NxSpace *s);
static int nx_window_call(unsigned slot,const NativeServices *api,NativeInstance self,
                          uint8_t *state,const NativeEvent *event);
static uint8_t *elapsed_page(unsigned slot){
    NxSpace *s=nx_windows+slot;
    if(s->tables||!nx_allocate(s,NX_SMALL,APP_PAGE))return NULL;
    return s->code;
}
static unsigned elapsed_memory(void){
    unsigned bytes=0;
    for(unsigned i=0;i<ELAPSED_SLOTS;i++)
        if(nx_windows[i].tables)bytes+=NX_PAGES(NX_SMALL)*4096;
    return bytes;
}
