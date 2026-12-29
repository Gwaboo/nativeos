// Bridge for callers that must retain a DMA buffer or register transaction.
// The engine does one readiness check per pass. Other owners may progress.
// Keep a single compiled bridge across the driver probes, even at -O3.
typedef int (*IoStep)(void *,Engine *);
static __attribute__((noipa)) int engine_join(IoStep step,void *ctx,void *owner,UINT64 cap){
    for(;;){
        Engine e={ticks(),cap};
        int rc=step(ctx,&e);
        if(rc)return rc;
        io_yield(owner,e.now+e.delay);
    }
}
typedef struct {Probe probe;void *ctx;UINT64 end;} ProbeWait;
static int probe_step(void *ctx,Engine *e){
    ProbeWait *w=ctx;
    return engine_poll(e,w->probe,w->ctx,w->end);
}
static __attribute__((noipa)) int engine_finish(Probe probe,void *ctx,void *owner,UINT64 end,UINT64 step){
    ProbeWait w={probe,ctx,end};
    return engine_join(probe_step,&w,owner,step);
}
typedef struct {
    volatile void *ptr;
    UINT32 mask,want,bytes,value;
} RegisterCheck;
static int register_probe(void *ctx){
    RegisterCheck *r=ctx;
    r->value=r->bytes==1?*(volatile UINT8 *)r->ptr:*(volatile UINT32 *)r->ptr;
    if(r->bytes==4&&r->value==~0u)return IO_FAILED;
    return (r->value&r->mask)==r->want;
}
static __attribute__((noipa)) int register_wait(volatile void *ptr,unsigned bytes,UINT32 mask,UINT32 want,
                         UINT64 timeout,UINT64 step){
    RegisterCheck r={ptr,mask,want,bytes,0};
    return engine_finish(register_probe,&r,NULL,ticks()+timeout,step)==IO_DONE;
}
