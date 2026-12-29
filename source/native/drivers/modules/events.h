// IRQs are hints shared across the EDU functions. Finish a snapshot before
// accepting another so a busy low slot cannot starve later slots.
static inline int module_ready(void){
    return !modules.locked&&(modules.more||(modules.waiting&&modules.irq!=module_irqs));
}
// Called only after module_ready() has checked work and ownership.
static void module_service(void){
    if(!modules.more){
        modules.irq=module_irqs;
        for(unsigned w=0;w<MODULE_WORDS;w++)modules.ready[w]|=modules.pending[w];
    }
    unsigned i=MAX_DEVICES;
    modules.more=0;
    for(unsigned w=0;w<MODULE_WORDS;w++){
        uint64_t bits=modules.ready[w];
        if(!bits)continue;
        if(i==MAX_DEVICES){
            i=w*64+__builtin_ctzll(bits);
            bits&=bits-1;
            modules.ready[w]=bits;
        }
        if(bits){modules.more=1;break;}
    }
    if(i>=MAX_DEVICES)return;
    Module *m=modules.slot[i];
    if(!m||!channel_busy(&m->channel))return;
    modules.locked=1;
    // The IRQ can reach us while an earlier timer batch still has the
    // watchdog queued. Never start the inbound phase past its deadline.
    if(channel_expired(&m->channel,ordered_time()))m->expired=1;
    if(m->draining||power_pending||m->expired)module_retire(m);
    else{
        uint32_t word;
        int rc=edu_complete(&m->port,&word);
        if(rc<0)module_retire(m);
        else if(rc){
            module_unwatch(m);
            if(!channel_retire(&m->channel,m->ticket)||
                module_call(&m->image,ND_COMPLETE,m->device,word))module_retire(m);
            desk.dirty=1;
        }
    }
    modules.locked=0;
}
// One action per foreground turn. Pending cancellations stay asleep until
// their interrupt or watchdog. A quarantined device vetoes the power action.
static int module_shutdown(void){
    if(modules.locked)return 0;
    if(!modules.count)return 1;
    for(unsigned i=0;i<MAX_DEVICES;i++){
        Module *m=modules.slot[i];
        if(!m)continue;
        if(m->quarantined)return -1;
        if(m->draining)continue;
        modules.locked=1;
        int rc=module_retire(m);
        modules.locked=0;
        if(rc<0)return -1;
        // Another binding may still need its first stop request. Do not
        // wait for an unrelated wake to make that foreground turn runnable.
        if(modules.count>(unsigned)(rc==0))modules.more=1;
        return !modules.count;
    }
    return 0;
}
