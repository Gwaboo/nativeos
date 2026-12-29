// ABI 1.0 mailbox for independently built windows. The only function
// addresses visible to a guest are offsets within its own return page.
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
               offsetof(NxMail,text)==112&&N_TEXT_MAX==96,"user reply offsets");
static int nx_window_call(unsigned slot,const NativeServices *api,NativeInstance self,
                          uint8_t *state,const NativeEvent *event){
    NxSpace *s=nx_windows+slot;
    if(!s->tables)return N_UNAVAILABLE;
    NxMail *m=(NxMail *)s->data;
    uintptr_t text=NX_FINISH+((uintptr_t)nx_user_text-(uintptr_t)nx_user_exit);
    uintptr_t alarm=NX_FINISH+((uintptr_t)nx_user_alarm-(uintptr_t)nx_user_exit);
    *m=(NxMail){.api={api->bytes,api->major,api->minor,api->granted,api->ticks_per_second,
        (__typeof__(api->set_text))text,(__typeof__(api->wake_at))alarm},.event=*event,.self=self};
    cp(m->state,state,APP_STATE);
    NxFrame frame={.rip=NX_TEXT,.rdi=NX_DATA,.rsi=self,
                   .rdx=NX_DATA+offsetof(NxMail,state),.rcx=NX_DATA+offsetof(NxMail,event)};
    if(nx_dispatch(s,&frame))return N_UNAVAILABLE;
    if((int)frame.rax!=N_OK)return N_FINISH;
    // Ignore all returned identity and API fields. Use only this launch's
    // grants and service table, and validate length before reading the label.
    if((m->actions&~api->granted)||m->length>N_TEXT_MAX)return N_INVALID;
    if((m->actions&N_TEXT)&&api->set_text(self,m->text,m->length)!=N_OK)return N_INVALID;
    if((m->actions&N_ALARM)&&api->wake_at(self,m->due)!=N_OK)return N_INVALID;
    cp(state,m->state,APP_STATE);
    return N_OK;
}
