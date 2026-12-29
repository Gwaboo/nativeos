// Only control sequences that need to preserve C locals across independent
// waits use a private stack. Ordinary submissions use just an IoWork.
#include "continuation.h"
typedef struct {
    IoWork work;
    UINT64 *base,*sp;
    IoRequest *wait;
    void (*run)(void);
} IoTask;
static IoTask *executing;

static void task_entry(void) __attribute__((noreturn));
static void task_entry(void){
    for(;;){
        IoTask *t=executing;
        t->run();
        t->run=NULL;
        io_switch(&t->sp);
    }
}
static void task_yield(IoRequest *r){
    IoTask *t=executing;
    t->wait=r;
    io_switch(&t->sp);
}
static int task_step(void *ctx,Engine *e){
    IoTask *t=ctx;
    IoRequest *r=t->wait;
    if(r){
        if(r->cap<e->delay)e->delay=r->cap;
        int rc=io_resume(r,e);
        if(!rc)return IO_PENDING;
        r->result=rc;
        t->wait=NULL;
    }
    executing=t;
    io_switch(&t->sp);
    executing=NULL;
    if(*t->base!=IO_GUARD)stop("Device stack overflow");
    if(!t->run)return IO_DONE;
    // One resume per pass. Probe a newly parked wait on the following
    // pass before sleeping, even if its interrupt was already consumed.
    e->delay=0;
    return IO_PENDING;
}
static int task_start(IoTask *t,void *owner,void (*run)(void)){
    if(t->run||!run)return 0;
    if(!t->base){
        t->base=(void *)(UINTN)pages_get(IO_STACK_PAGES,0);
        if(!t->base)return 0;
        t->sp=io_frame(t->base,task_entry);
    }
    if(!io_submit(&t->work,task_step,t,owner))return 0;
    t->run=run;
    return 1;
}
