// Get firmware CPU identities and reserve separate, page-aligned SIPI vectors
// before ExitBootServices. Each worker runs its own queue and bounded
// jobs. Package frequency control is optional and separately gated.
#include "worker.h"
#include "simd.h"
#ifndef LAB_SPEED_H
#define LAB_SPEED_H
extern const UINT8 speed_start[],speed_end[];
static volatile UINT32 *speed_pages[3];
static int speed_ready,wide_apic;
static Simd boot_simd;
static unsigned speed_sequence;
static volatile UINT32 *local_apic;

static void speed_prepare(void){
    EFI_GUID guid=EFI_MP_SERVICES_PROTOCOL_GUID;
    EFI_MP_SERVICES_PROTOCOL *mp=NULL;
    UINTN total=0,on=0;
    if(!hz||EFI_ERROR(BS->LocateProtocol(&guid,NULL,(VOID**)&mp))||
       EFI_ERROR(mp->GetNumberOfProcessors(mp,&total,&on))||total!=4||on!=4)return;
    UINT32 bsp=cpu_leaf(1,0).b>>24,ids[4]={bsp};
    unsigned n=1;
    for(unsigned i=0;i<4;i++){
        EFI_PROCESSOR_INFORMATION p={0};
        if(EFI_ERROR(mp->GetProcessorInfo(mp,i,&p))||p.ProcessorId>=255||
           (p.StatusFlag&6)!=6||p.Location.Package||p.Location.Thread)return;
        if(p.StatusFlag&1){if(p.ProcessorId!=bsp)return;continue;}
        if(n>=4)return;
        for(unsigned j=0;j<n;j++)if(ids[j]==p.ProcessorId)return;
        ids[n++]=p.ProcessorId;
    }
    UINTN size=(UINTN)speed_end-(UINTN)speed_start;
    if(n!=4||size<=AP_ENTRY64||size>AP_CODE_LIMIT)return;
    EFI_PHYSICAL_ADDRESS pool=0x9ffff;
    if(EFI_ERROR(BS->AllocatePages(AllocateMaxAddress,EfiLoaderCode,3,&pool))||pool<4096)return;
    for(unsigned i=0;i<3;i++){
        UINT32 addr=(UINT32)pool+i*4096;
        UINT8 *page=(UINT8 *)(UINTN)addr;
        zero(page,4096);cp(page,speed_start,size);
        cp(page+JOB_CLOCK,(UINT8 *)&hz,8);
        UINT32 table=addr+AP_GDT,entry=addr+AP_ENTRY32;
        cp(page+AP_GDTR+2,(UINT8 *)&table,4);
        cp(page+AP_FAR32,(UINT8 *)&entry,4);
        page[AP_EXPECTED_ID]=ids[i+1];
        speed_pages[i]=(volatile UINT32 *)(UINTN)addr;
    }
}
static int speed_icr_idle(void){
    if(wide_apic)return 1;
    return io_register(local_apic+0x300/4,4,4096,0,ticks_ms(10),ticks_us(20));
}
static void speed_deliver(UINT32 dest,UINT32 vector){
    if(wide_apic){
        __asm__ volatile("mfence;lfence;wrmsr"::"c"(0x830),"a"(vector),"d"(dest):"memory");
    }else{
        fence();
        if(!(vector&(3u<<18)))local_apic[0x310/4]=dest<<24;
        local_apic[0x300/4]=vector;
    }
}
static int speed_ipi(UINT32 dest,UINT32 vector){
    if(dest>=255||dest==(cpu_leaf(1,0).b>>24)||!speed_icr_idle())return 0;
    speed_deliver(dest,vector);
    return speed_icr_idle();
}
#include "mailbox.h"
static int speed_send(volatile UINT32 *p,UINT32 word){
    UINT32 id=p[AP_EXPECTED_ID/4];
    if(!p[AP_ACK/4]){
        p[AP_SPEED/4]=word;
        if(!speed_ipi(id,0xc500))return 0;
        io_delay(ticks_ms(10));
        if(!speed_ipi(id,0x4600|((UINTN)p>>12)))return 0;
        io_delay(ticks_ms(1));
        if(p[AP_ACK/4]!=word&&!speed_ipi(id,0x4600|((UINTN)p>>12)))return 0;
    }else if(!worker_post(p,AP_SPEED,word))return 0;
    if(!io_register(p+AP_ACK/4,4,~0u,word,ticks_ms(100),ticks_us(100)))return 0;
    // Startup proves identity and liveness separately from speed readback.
    return p[AP_ID/4]==id&&(!speed_ready||p[AP_RATIO/4]==(word&255));
}
static int speed_all(unsigned ratio){
    // A zero ratio is reserved for the first frequency-neutral handshake.
    if(!speed_pages[2]||ratio>31||(ratio&&ratio<8)||(!ratio&&speed_sequence))return 0;
    UINT32 word=(++speed_sequence<<8)|ratio;
    int ok=1;
    for(unsigned i=0;i<3;i++)if(!speed_send(speed_pages[i],word))ok=0;
    return ok;
}
static unsigned speed_confirmed(unsigned ratio){
    if(ratio<8||ratio>31||(speed_ready&&!speed_pages[0][AP_SPEED_MODE/4]))return 0;
    unsigned count=1;
    if(speed_ready)for(unsigned i=0;i<3;i++){
        volatile UINT32 *p=speed_pages[i];
        count+=p[AP_ACK/4]!=0 && p[AP_ACK/4]==p[AP_SPEED/4] &&
               p[AP_RATIO/4]==ratio && p[AP_ID/4]==p[AP_EXPECTED_ID/4];
    }
    return count;
}
#include "core/timers/clock.h"
// Enter long mode with the same four-level mapping as the boot processor.
// CR3 is initially loaded from 32-bit code, so mirror the top level below
// 4 GiB even when the active root lives high in RAM.
static int worker_mapping(void){
    UINT64 cr3,cr4;
    __asm__ volatile("mov %%cr3,%0;mov %%cr4,%1":"=r"(cr3),"=r"(cr4));
    if(cr4&(1ULL<<12))return 0;
    UINT64 root=cr3&0x000ffffffffff000ULL;
    if(!root||root>=(1ULL<<47))return 0;
    // The SIPI trampoline must remain writable and executable after PG.
    for(unsigned i=0;i<3;i++){
        UINT64 a=(UINTN)speed_pages[i],table=root;
        for(unsigned shift=39;shift>=12;shift-=9){
            if(!table||table>=(1ULL<<47))return 0;
            UINT64 e=((const UINT64 *)(UINTN)table)[(a>>shift)&511];
            if((e&3)!=3||(e>>63))return 0;
            table=e&0x000ffffffffff000ULL;
            if(shift==12||(e&128)){
                if(shift==39||((a^table)>>shift))return 0;
                break;
            }
        }
    }
    UINT64 low=pages_get(1,1);
    if(!low)return 0;
    // Reserve each worker's three stack pages and a private IDT above
    // its stack. No interrupt tables are stored in the EFI for idle slots.
    enum { STACK_PAGES=3, WORKER_PAGES=STACK_PAGES+1 };
    UINT64 stacks=pages_get(3*WORKER_PAGES,0);
    if(!stacks){pages_put(low);return 0;}
    cp((UINT8 *)(UINTN)low,(const UINT8 *)(UINTN)root,4096);
    UINT32 nx=cpu_counter(0xc0000080)&0x800,bsp=cpu_leaf(1,0).b>>24;
    for(unsigned i=0;i<3;i++){
        volatile UINT32 *p=speed_pages[i];
        p[AP_PML4/4]=(UINT32)low;
        p[AP_NX/4]=nx;
        p[AP_FAR64/4]=(UINT32)(UINTN)p+AP_ENTRY64;
        p[(AP_FAR64+4)/4]=24;
        UINT64 top=stacks+(WORKER_PAGES*i+STACK_PAGES)*4096;
        UINT64 entry=(UINTN)worker_enter,step=(UINTN)worker_step,request=(UINTN)speed_request;
        cp((UINT8 *)p+AP_STACK,(UINT8 *)&top,8);
        cp((UINT8 *)p+AP_ENTER,(UINT8 *)&entry,8);
        cp((UINT8 *)p+AP_STEP,(UINT8 *)&step,8);
        cp((UINT8 *)p+AP_REQUEST,(UINT8 *)&request,8);
        p[AP_BSP_ID/4]=bsp;
        p[AP_TIMER_MODE/4]=tsc_mode?2:1;
        p[AP_LAPIC_HZ/4]=lapic_hz;
    }
    return 1;
}
// AP timers can fire while the next sibling is starting. Check once
// collectively before handing any worker a timed job.
static int workers_ticking(void *ctx){
    (void)ctx;
    for(unsigned k=0;k<3;k++)if(!speed_pages[k][AP_TIMER_COUNT/4])return IO_PENDING;
    return IO_DONE;
}
static __attribute__((cold)) void speed_init(int test){
    if(!clock_ready||!speed_pages[2])return;
    int control=!test&&speed_allowed();
    if(!worker_mapping())return;
    for(unsigned i=0;i<3;i++)speed_pages[i][AP_SPEED_MODE/4]=test?SPEED_MOCK:control;
    if(!speed_all(control||test?31:0)||
       io_probe(workers_ticking,NULL,NULL,ticks()+ticks_ms(100),ticks_ms(1))!=IO_DONE)return;
    speed_ready=1;
    if(!control||speed_confirmed(31)!=4||!(cpu_leaf(6,0).a&128))return;
    // HWP is package scoped and remains enabled until reset. Only access
    // HWP capabilities after enabling and verifying IA32_PM_ENABLE.
    __asm__ volatile("wrmsr"::"c"(0x770),"a"(1),"d"(0):"memory");
    if(!(cpu_counter(0x770)&1))return;
    speed_caps=(UINT32)cpu_counter(0x771);
    for(unsigned i=0;i<3;i++)speed_pages[i][AP_SPEED_MODE/4]=SPEED_HWP;
    UINT32 state[4]={0};
    apply_frequency(3100,state);
}
#endif
