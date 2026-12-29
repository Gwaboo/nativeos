// Intel SDM vol. 3A, chapters 4–7. The BSP enters at CPL3 with a private
// interrupt stack. No app pointer is ever passed to a host call.
#include <stddef.h>
#include "address.h"
typedef struct {
    uint64_t r15,r14,r13,r12,r11,r10,r9,r8,rbp,rdi,rsi,rdx,rcx,rbx,rax;
    uint64_t vector,rip,cs,flags,rsp,ss;
} NxFrame;
typedef struct {
    uint64_t host_sp,host_root,cr0,cr4;
    uint16_t cs,ss,ds,es,fs,gs,tr,pad;
    TablePtr app_gdt,app_idt,host_gdt,host_idt,shadow;
    uint64_t gdt[7];
    uint8_t tss[104],old[1024];
} NxControl;
typedef union {
    NxControl c;
    struct {uint8_t reserved[3928];NxFrame frame;};
} NxPage;
_Static_assert(offsetof(NxControl,app_gdt)==48&&offsetof(NxControl,shadow)==88,"gate layout");
_Static_assert(sizeof(NxPage)==4096&&sizeof(NxFrame)==168,"interrupt stack layout");
static NxPage nx_page __attribute__((aligned(4096)));
static uint32_t nx_idt[256][4] __attribute__((aligned(4096)));
extern void nx_enter(NxPage *control,uint64_t tables);
extern const uint8_t nx_vectors[],nx_end[];
extern const uint8_t nx_user_exit[],nx_user_text[],nx_user_alarm[],nx_user_end[];
static unsigned nx_busy,nx_private_tr,nx_initialized;
static int nx_prepare_tables(void){
    NxControl *c=&nx_page.c;
    uint16_t ldt;
    uint64_t cr4;
    __asm__ volatile("sgdt %0;sidt %1;str %2;sldt %3;mov %%cr4,%4"
        :"=m"(c->host_gdt),"=m"(c->host_idt),"=r"(c->tr),"=r"(ldt),"=r"(cr4));
    // No LA57, PCID, user protection keys or CET until their extra state
    // can be saved. Never silently fall back to supervisor execution.
    if(ldt||cr4&((1u<<12)|(1u<<17)|(1u<<22)|(1u<<23))||
       !(cpu_leaf(0x80000001u,0).d&(1u<<20)))return 0;
    if(nx_private_tr&&c->tr==40)c->tr=0;
    if(c->tr){
        unsigned off=c->tr;
        if(off&7||off+16>sizeof c->old||off+15>c->host_gdt.limit)return 0;
        cp(c->old+off,(void *)(uintptr_t)(c->host_gdt.base+off),16);
        if((c->old[off+5]&0x9f)!=0x8b)return 0;
        c->shadow=(TablePtr){sizeof c->old-1,(uintptr_t)c->old};
    }
    if(nx_initialized)return 1;
    c->app_gdt=(TablePtr){sizeof c->gdt-1,(uintptr_t)c->gdt};
    c->app_idt=(TablePtr){sizeof nx_idt-1,(uintptr_t)nx_idt};
    c->gdt[1]=0x00af9b000000ffffULL;
    c->gdt[2]=0x00cf93000000ffffULL;
    c->gdt[3]=0x00cff3000000ffffULL;
    c->gdt[4]=0x00affb000000ffffULL;
    uintptr_t tss=(uintptr_t)c->tss,top=(uintptr_t)&nx_page+4096;
    c->gdt[5]=103|((tss&0xffffff)<<16)|((tss&0xff000000)<<32)|(0x89ULL<<40);
    c->gdt[6]=tss>>32;
    cp(c->tss+4,(uint8_t *)&top,8);
    c->tss[102]=sizeof c->tss; // no I/O bitmap
    for(unsigned i=0;i<256;i++){
        uintptr_t pc=(uintptr_t)nx_vectors+i*16;
        set_gate(nx_idt[i],8,pc);
        nx_idt[i][2]=pc>>32;
    }
    nx_idt[128][1]|=0x6000; // the only callable gate terminates this program
    nx_initialized=1;
    return 1;
}
static void nx_msr(unsigned index,uint64_t val){
    __asm__ volatile("wrmsr"::"c"(index),"a"((uint32_t)val),"d"((uint32_t)(val>>32)):"memory");
}
static void nx_step(uint64_t root){
    const unsigned efer=0xc0000080,fs=0xc0000100,gs=0xc0000101;
    uint64_t mode=cpu_counter(efer),f=cpu_counter(fs),g=cpu_counter(gs);
    uint64_t cr2;
    __asm__ volatile("mov %%cr2,%0":"=r"(cr2));
    int sep=!!(cpu_leaf(1,0).d&(1u<<11));
    uint64_t se=sep?cpu_counter(0x174):0;
    if(se)nx_msr(0x174,0);
    uint64_t app_mode=(mode|0x800)&~1ULL; // NX on, no inherited SYSCALL
    if(app_mode!=mode)nx_msr(efer,app_mode);
    // Each LTR sets the busy bit, including the restore on a timer IRQ.
    // Re-arm both private descriptors on every slice of the same program.
    if(nx_page.c.tr)nx_page.c.old[nx_page.c.tr+5]&=~2;
    nx_page.c.gdt[5]&=~(2ULL<<40);
    nx_enter(&nx_page,root);
    __asm__ volatile("mov %0,%%cr2"::"r"(cr2):"memory");
    nx_private_tr=!nx_page.c.tr;
    nx_msr(fs,f);
    nx_msr(gs,g);
    if(mode!=app_mode)nx_msr(efer,mode);
    if(se)nx_msr(0x174,se);
}
// Acknowledge each physical vector once, with IF clear, mirroring irq.S.
static void nx_irq(unsigned v){
    if(v==VECTOR_SPURIOUS)return;
    if(v==VECTOR_CLOCK)clock_irqs++;
    else{
        switch(v){
        case VECTOR_ETHER: ether_irqs++; break;
        case VECTOR_AUDIO: audio_irqs++; break;
        case VECTOR_USB: usb_irqs++; break;
        case VECTOR_NV: nv_irqs++; break;
        case VECTOR_WORKER: worker_irqs++; break;
        case VECTOR_MODULE: module_irqs++; break;
        case VECTOR_WIFI: wifi_irqs++; break;
        default: other_irqs++; break;
        }
        device_pending=1;
        if(!irq_waiting)foreground_irqs++;
    }
    apic_write(0xb0,0);
}
static void nx_release(NxSpace *s){
    if(!s->tables)return;
    zero((uint8_t *)s->tables,NX_PAGES(s->span)*4096);
    pages_put((uintptr_t)s->tables);
    *s=(NxSpace){0};
}
static int nx_allocate(NxSpace *s,unsigned span,unsigned bytes){
    uintptr_t gate=(uintptr_t)nx_enter&~4095ULL;
    unsigned gate_pages=((uintptr_t)nx_end-gate+4095)>>12;
    unsigned stub=(uintptr_t)nx_user_end-(uintptr_t)nx_user_exit;
    if(stub>4096||!bytes||bytes>span*4096)return 0;
    uint64_t base=pages_get(NX_PAGES(span),0);
    if(!base)return 0;
    zero((uint8_t *)base,NX_PAGES(span)*4096);
    if(!nx_layout(s,(void *)base,span,bytes)){
        pages_put(base);*s=(NxSpace){0};return 0;
    }
    if(!nx_map(s,gate,gate,gate_pages,0)||!nx_supervisor(s,(uintptr_t)&nx_page)||
       !nx_supervisor(s,(uintptr_t)nx_idt)){
        nx_release(s);return 0;
    }
    cp(s->finish,(uint8_t *)nx_user_exit,stub);
    return 1;
}
// Only the active slice owns the transition stack. An interrupted program
// retains its registers on the calling task's stack across engine turns.
static const char *nx_dispatch_limit(NxSpace *s,NxFrame *frame,unsigned quanta){
    if(nx_busy||!clock_ready||!interrupts_enabled()||!nx_prepare_tables())
        return "CPU isolation unavailable.";
    frame->cs=35;frame->ss=27;frame->flags=0x202;frame->rsp=NX_TOP-8;
    s->stack[s->span*512-1]=NX_FINISH;
    uint64_t quantum=ticks_us(250),left=quantum*quanta;
    // Account for early device interrupts by elapsed ticks. Bound retries
    // separately so a noisy device cannot monopolize the engine.
    for(unsigned turn=0;turn<128;turn++){
        __asm__ volatile("cli":::"memory");
        uint64_t now=ordered_time(),when=now+(left<quantum?left:quantum);
        if(timers.head&&tick_before(timers.head->due,when)){
            when=timers.head->due;
            if(!tick_before(now,when)){
                __asm__ volatile("sti":::"memory");
                device_turn();
                continue;
            }
        }
        nx_busy=1;
        nx_page.frame=*frame;
        clock_until(now,when);
        nx_step((uintptr_t)s->tables);
        uint64_t spent=ordered_time()-now;
        *frame=nx_page.frame;
        unsigned v=frame->vector;
        if(v>=32&&v!=128)nx_irq(v);
        clock_disarm();
        timer_rearm();
        nx_busy=0;
        __asm__ volatile("sti":::"memory");
        if(frame->cs!=35||frame->ss!=27)return "Invalid program context.";
        if(v==128)return NULL;
        if(v<32)return v==14?"Memory fault.":v==13?"Protection fault.":
            v==7?"Integer instructions only.":"Program fault.";
        if(frame->rip>=0x800000000000ULL||frame->rsp>=0x800000000000ULL)
            return "Invalid program context.";
        device_turn();
        // A late timer can arrive at the entry instruction, before user
        // code executes. One interrupted slice can spend at most one
        // quantum of credit. Early IRQs still debit actual elapsed ticks.
        if(spent>quantum)spent=quantum;
        if(spent>=left)return "Execution time limit.";
        left-=spent;
    }
    return "Interrupt retry limit.";
}
static const char *nx_dispatch(NxSpace *s,NxFrame *frame){
    return nx_dispatch_limit(s,frame,s->span==NX_SMALL?4:32);
}
#include "local.h"
static int native_x64_run(const unsigned char *code,unsigned size,unsigned entry,int *result){
    nx_reason="Invalid NX64 image.";
    nx_output[0]=0;
    if(!code||!size||size>NX_MAX||entry>=size||!result||nx_busy)return 0;
    NxSpace s={0};
    if(!nx_allocate(&s,NX_FULL,size)){
        nx_reason="No private address space.";return 0;
    }
    cp(s.code,(uint8_t *)code,size);
    NxFrame frame={.rip=NX_TEXT+entry};
    nx_reason=nx_dispatch(&s,&frame);
    if(!nx_reason){
        *result=(int)frame.rax;
        if(!*result&&nx_mail(&s)->magic==NX_MAIL_WINDOW){
            if(nx_local_open(&s,entry))return NX64_OPENED;
            nx_reason="Invalid x86-64 window reply.";
            nx_release(&s);return 0;
        }
        const uint8_t *text=s.data+NX_MAX-sizeof nx_output;
        unsigned n=0;
        while(n<sizeof nx_output-1&&text[n]>=32&&text[n]<127){
            nx_output[n]=(char)text[n];n++;
        }
        nx_output[n]=0;
    }
    nx_release(&s);
    return !nx_reason;
}
#include "window.h"
