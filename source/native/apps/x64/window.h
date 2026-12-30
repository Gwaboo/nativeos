// ABI 1.0 mailbox for independently built windows. Applications run as
// trusted ring-0 kernel code in a cloned kernel address space; the service
// pointers are the host's checked callbacks in that same map.
typedef struct {
    NativeServices api;
    NativeEvent event;
    NativeInstance self;
    _Alignas(16) uint8_t state[APP_STATE];
    uint64_t due;
    uint32_t length,actions;
    char text[N_TEXT_MAX];
} NxMail;
_Static_assert(offsetof(NxMail,self)==64&&offsetof(NxMail,due)==96&&
               offsetof(NxMail,length)==104&&offsetof(NxMail,actions)==108&&
               offsetof(NxMail,text)==112&&N_TEXT_MAX==96,"window reply offsets");
static int nx_window_call(unsigned slot,const NativeServices *api,NativeInstance self,
                          uint8_t *state,const NativeEvent *event){
    NxSpace *s=nx_windows+slot;
    if(!s->tables||nx_busy)return N_UNAVAILABLE;
    NxMail *m=(NxMail *)s->data;
    *m=(NxMail){.api=*api,.event=*event,.self=self};
    cp(m->state,state,APP_STATE);
    nx_busy=1;
    int rc=nx_step(s,NX_DATA,self,NX_DATA+offsetof(NxMail,state),NX_DATA+offsetof(NxMail,event));
    nx_busy=0;
    if(rc!=N_OK)return N_FINISH;
    // Ignore all returned identity and API fields. Use only this launch's
    // grants and service table, and validate length before reading the label.
    if((m->actions&~api->granted)||m->length>N_TEXT_MAX)return N_INVALID;
    if((m->actions&N_TEXT)&&api->set_text(self,m->text,m->length)!=N_OK)return N_INVALID;
    if((m->actions&N_ALARM)&&api->wake_at(self,m->due)!=N_OK)return N_INVALID;
    cp(state,m->state,APP_STATE);
    return N_OK;
}
