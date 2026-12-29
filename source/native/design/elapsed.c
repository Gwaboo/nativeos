// Example independent app. The desktop owns its window. No polling or heap.
#include "native.h"

typedef struct { uint64_t opened; } Elapsed;
const NativeAppInfo native_app_info={
    sizeof(NativeAppInfo),N_APP_MAJOR,N_APP_MINOR,N_TEXT|N_ALARM,sizeof(Elapsed),0
};

int32_t native_app_step(const NativeServices *api,NativeInstance self,
                        void *state,const NativeEvent *event){
    Elapsed *s=state;
    if(event->kind==N_CLOSE)return N_OK;
    if(event->kind==N_OPEN)s->opened=event->now;
    else if(event->kind!=N_TIMER)return N_INVALID;

    const uint64_t rate=api->ticks_per_second;
    const uint64_t elapsed=event->now-s->opened;
    uint64_t seconds=elapsed/rate;
    char text[22];
    uint32_t pos=sizeof text;
    text[--pos]='s';
    text[--pos]=' ';
    do{
        text[--pos]=(char)('0'+seconds%10);
        seconds/=10;
    }while(seconds);
    int32_t rc=api->set_text(self,text+pos,(uint32_t)sizeof text-pos);
    if(rc!=N_OK)return rc;
    // Skip late periods in one step and keep the original phase.
    return api->wake_at(self,event->now+(rate-elapsed%rate));
}
