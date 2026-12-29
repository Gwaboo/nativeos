// Get firmware CPU identities and reserve separate, page-aligned SIPI vectors
// before ExitBootServices. Only the boot processor runs the application.
// Each sibling executes bounded jobs and handles shared speed requests.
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
    if(n!=4||size<=0x400||size>0xb00)return;
    EFI_PHYSICAL_ADDRESS pool=0x9ffff;
    if(EFI_ERROR(BS->AllocatePages(AllocateMaxAddress,EfiLoaderCode,3,&pool))||pool<4096)return;
    for(unsigned i=0;i<3;i++){
        UINT32 addr=(UINT32)pool+i*4096;
        UINT8 *page=(UINT8 *)(UINTN)addr;
        zero(page,4096);cp(page,speed_start,size);
        cp(page+JOB_CLOCK,(UINT8 *)&hz,8);
        UINT32 table=addr+0x1c0,entry=addr+0x40;
        cp(page+0x1b2,(UINT8 *)&table,4);
        cp(page+0x1b8,(UINT8 *)&entry,4);
        page[0x200]=ids[i+1];
        speed_pages[i]=(volatile UINT32 *)(UINTN)addr;
    }
}
static int speed_icr_idle(void){
    if(wide_apic)return 1;
    UINT64 t=ticks();
    while(local_apic[0x300/4]&4096){
        if(ticks()-t>hz/100)return 0;
        io_yield(NULL,ticks()+hz/50000);
    }
    return 1;
}
static int speed_ipi(UINT32 dest,UINT32 vector){
    if(dest>=255||dest==(cpu_leaf(1,0).b>>24)||!speed_icr_idle())return 0;
    if(wide_apic){
        __asm__ volatile("mfence;lfence;wrmsr"::"c"(0x830),"a"(vector),"d"(dest):"memory");
    }else{
        local_apic[0x310/4]=dest<<24;
        local_apic[0x300/4]=vector;
    }
    return speed_icr_idle();
}
static int speed_send(volatile UINT32 *p,UINT32 word){
    UINT32 id=p[0x200/4];
    int start=!p[0x300/4];
    p[0x280/4]=word;
    __asm__ volatile("mfence":::"memory");
    if(start){
        if(!speed_ipi(id,0xc500))return 0;
        waitms(10);
        if(!speed_ipi(id,0x4600|((UINTN)p>>12)))return 0;
        waitms(1);
        if(p[0x300/4]!=word&&!speed_ipi(id,0x4600|((UINTN)p>>12)))return 0;
    }
    UINT64 t=ticks();
    while(p[0x300/4]!=word){
        if(ticks()-t>hz/10)return 0;
        io_yield(NULL,ticks()+hz/50000);
    }
    return p[0x308/4]==id&&p[0x304/4]==(word&255);
}
static int speed_all(unsigned ratio){
    if(!speed_ready||ratio<8||ratio>31)return 0;
    UINT32 word=(++speed_sequence<<8)|ratio;
    int ok=1;
    for(unsigned i=0;i<3;i++)if(!speed_send(speed_pages[i],word))ok=0;
    return ok;
}
// AP startup needs INIT/SIPI. A running worker only needs one store
// to its monitored line. Publish to every worker before checking replies.
static int speed_post(unsigned ratio){
    if(!speed_ready||ratio<8||ratio>31)return 0;
    for(unsigned i=0;i<3;i++){
        volatile UINT32 *p=speed_pages[i];
        if(!p[0x300/4]||p[0x308/4]!=p[0x200/4])return 0;
    }
    UINT32 word=(++speed_sequence<<8)|ratio;
    for(unsigned i=0;i<3;i++)speed_pages[i][0x280/4]=word;
    fence();
    return 1;
}
static unsigned speed_confirmed(unsigned ratio){
    unsigned count=1;
    if(speed_ready)for(unsigned i=0;i<3;i++){
        volatile UINT32 *p=speed_pages[i];
        count+=p[0x300/4]!=0 && p[0x300/4]==p[0x280/4] &&
               p[0x304/4]==ratio && p[0x308/4]==p[0x200/4];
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
    const unsigned stack_pages=3;
    UINT64 stacks=pages_get(3*stack_pages,0);
    if(!stacks){pages_put(low);return 0;}
    cp((UINT8 *)(UINTN)low,(const UINT8 *)(UINTN)root,4096);
    UINT32 nx=cpu_counter(0xc0000080)&0x800;
    for(unsigned i=0;i<3;i++){
        volatile UINT32 *p=speed_pages[i];
        p[0x230/4]=(UINT32)low;
        p[0x234/4]=nx;
        p[0x238/4]=(UINT32)(UINTN)p+0x400;
        p[0x23c/4]=24;
        UINT64 top=stacks+(i+1)*stack_pages*4096;
        UINT64 entry=(UINTN)worker_enter,step=(UINTN)worker_step;
        cp((UINT8 *)p+0x248,(UINT8 *)&top,8);
        cp((UINT8 *)p+0x260,(UINT8 *)&entry,8);
        cp((UINT8 *)p+0x268,(UINT8 *)&step,8);
    }
    return 1;
}
static void speed_init(int test){
    if(!speed_pages[2]||!(cpu_leaf(1,0).d&512))return;
    if(!test && ((perf_result&255)!=PERF_REQUEST||!(perf_result>>24)||
       (turbo_state!=TURBO_ENABLED && turbo_state!=TURBO_ALREADY)))return;
    UINT64 base=cpu_counter(0x1b);
    if((base&0x900)!=0x900||(base&~0xfffULL)!=0xfee00000)return;
    if(!worker_mapping())return;
    wide_apic=(base>>10)&1;
    local_apic=(volatile UINT32 *)(UINTN)0xfee00000;
    for(unsigned i=0;i<3;i++)speed_pages[i][0x204/4]=!test;
    speed_ready=1;
    clock_setup();
    if(!speed_all(31)||test||!(cpu_leaf(6,0).a&128))return;
    // HWP is package scoped and remains enabled until reset. Only access
    // HWP capabilities after enabling and verifying IA32_PM_ENABLE.
    __asm__ volatile("wrmsr"::"c"(0x770),"a"(1),"d"(0):"memory");
    if(!(cpu_counter(0x770)&1))return;
    speed_caps=(UINT32)cpu_counter(0x771);
    for(unsigned i=0;i<3;i++)speed_pages[i][0x204/4]=2;
    UINT32 state[4]={0};
    lab_frequency(3100,state);
}
#endif
