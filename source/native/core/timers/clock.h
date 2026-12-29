// One-shot timers. On CPUs with TSC deadline, program an absolute timestamp.
// QEMU TCG uses a local APIC countdown calibrated against the same TSC.
// See Intel SDM vol. 3A, Local APIC timer and interrupt delivery.
#ifndef LAB_CLOCK_H
#define LAB_CLOCK_H
#include "../interrupts/vectors.h"
typedef struct __attribute__((packed)){UINT16 limit;UINT64 base;} TablePtr;
static UINT32 bsp_vectors[256][4] __attribute__((aligned(16)));
static UINT32 ap_vectors[3][256][4] __attribute__((aligned(16)));
static TablePtr native_table,firmware_table;
volatile UINT32 device_pending,irq_waiting;
volatile UINT64 foreground_irqs;
static UINT64 command_due,naps,nap_ticks,empty_waits;
extern void wifi_vector(void),audio_vector(void),usb_vector(void),nv_vector(void),clock_vector(void),ether_vector(void),other_vector(void),spurious_vector(void);
volatile UINT64 wifi_irqs,audio_irqs,usb_irqs,nv_irqs,clock_irqs,ether_irqs,other_irqs;
int irq_x2;
static int clock_ready,tsc_mode;
static UINT32 lapic_hz;
static UINT32 apic_read(unsigned reg){
    return wide_apic?(UINT32)cpu_counter(0x800+reg/16):local_apic[reg/4];
}
static void apic_write(unsigned reg,UINT32 val){
    if(wide_apic)__asm__ volatile("wrmsr"::"c"(0x800+reg/16),"a"(val),"d"(0):"memory");
    else local_apic[reg/4]=val;
}
static void set_gate(UINT32 *gate,UINT16 cs,UINT64 addr){
    gate[0]=(UINT32)cs<<16|(UINT16)addr;
    gate[1]=((UINT32)addr&0xffff0000u)|0x8e00;
}
static void bsp_gate(unsigned i,UINT16 cs,void (*fn)(void)){
    UINT64 address=(UINTN)fn;
    set_gate(bsp_vectors[i],cs,address);
    bsp_vectors[i][2]=(UINT32)(address>>32);
}
static void clock_arm(UINT64 delta){
    if(tsc_mode){
        UINT64 when=delta?ordered_time()+delta:0;
        __asm__ volatile("wrmsr"::"c"(0x6e0u),"a"((UINT32)when),"d"((UINT32)(when>>32)):"memory");
    }else{
        UINT64 n=delta*lapic_hz/hz;
        apic_write(0x380,delta&&!n?1:(UINT32)n);
    }
}
static int interrupts_enabled(void){
    UINT64 flags;
    __asm__ volatile("pushfq;popq %0":"=r"(flags)::"memory");
    return !!(flags&512);
}
// A command can become due while the executor is still servicing a frame.
// Its absolute deadline is authoritative even if the timer is borrowed
// for an earlier DMA watchdog or the client cancels the request.
static void command_timer(UINT64 deadline){
    if(deadline==command_due)return;
    command_due=deadline;
    if(!clock_ready)return;
    UINT64 now=ticks();
    clock_arm(deadline>now?deadline-now:0);
}
// The BSP owns its IDT throughout Native execution. Keep the original
// firmware call environment for runtime services and restore IF on return.
static inline void firmware_enter(void){
    if(clock_ready)__asm__ volatile("cli;lidt %0"::"m"(firmware_table):"memory");
}
static inline void firmware_leave(void){
    if(clock_ready)__asm__ volatile("lidt %0;sti"::"m"(native_table):"memory");
}
static int firmware_time(EFI_TIME *t){
    if(!RT||!RT->GetTime)return 0;
    firmware_enter();
    EFI_STATUS status=RT->GetTime(t,NULL);
    firmware_leave();
    return !EFI_ERROR(status);
}
// With IF clear, consume an already delivered wake or commit to sleep.
// STI's interrupt shadow covers HLT. Pending hardware wakes it immediately.
// Nothing in an ISR borrows the foreground's buffers or changes its timer.
static int clock_sleep(UINT64 start,UINT64 delay){
    int slept=0;
    __asm__ volatile("cli":::"memory");
    UINT64 now=ticks(),elapsed=now-start;
    if(!device_pending&&elapsed<delay){
        UINT64 delta=delay-elapsed;
        if(command_due>now&&command_due-now<delta)delta=command_due-now;
        irq_waiting=1;
        clock_arm(delta);
        __asm__ volatile("sti;hlt;cli":::"memory");
        irq_waiting=0;
        now=ticks();
        clock_arm(command_due>now?command_due-now:0);
        slept=1;
    }
    device_pending=0;
    __asm__ volatile("sti":::"memory");
    return slept;
}
static void clock_setup(void){
    TablePtr old; UINT16 cs;
    __asm__ volatile("sidt %0;mov %%cs,%1":"=m"(old),"=r"(cs));
    if(!cs||!old.base||old.limit<511)return;
    cp((UINT8 *)bsp_vectors,(UINT8 *)(UINTN)old.base,512);
    for(unsigned i=32;i<256;i++)bsp_gate(i,cs,other_vector);
    bsp_gate(VECTOR_CLOCK,cs,clock_vector);
    bsp_gate(VECTOR_WIFI,cs,wifi_vector);
    bsp_gate(VECTOR_AUDIO,cs,audio_vector);
    bsp_gate(VECTOR_USB,cs,usb_vector);
    bsp_gate(VECTOR_NV,cs,nv_vector);
    bsp_gate(VECTOR_ETHER,cs,ether_vector);
    bsp_gate(VECTOR_SPURIOUS,cs,spurious_vector);
    native_table=(TablePtr){sizeof(bsp_vectors)-1,(UINTN)bsp_vectors};
    irq_x2=wide_apic;
    // Keep legacy IRQs below this CPU's task priority. The only programmed
    // sources above it are the local timer, NIC, NVMe, Wi-Fi, HD Audio and xHCI.
    apic_write(0x80,0xd0);
    apic_write(0xf0,(apic_read(0xf0)&~255u)|0x100|VECTOR_SPURIOUS);
    tsc_mode=!!(cpu_leaf(1,0).c&(1u<<24));
    apic_write(0x320,0x10000|VECTOR_CLOCK);
    apic_write(0x380,0);
    if(!tsc_mode){
        apic_write(0x3e0,3); // divide by 16
        UINT64 start=ordered_time();
        apic_write(0x380,0xffffffff);
        waitms(10);
        UINT64 n=0xffffffffu-apic_read(0x390);
        UINT64 dt=ordered_time()-start;
        apic_write(0x380,0);
        if(!dt||n<100||n>50000000)return;
        lapic_hz=(UINT32)(n*hz/dt);
        if(!lapic_hz||lapic_hz>1000000000u)return;
    }
    apic_write(0x320,VECTOR_CLOCK|(tsc_mode?0x40000:0));
    fence();
    // Prove delivery with a bounded spin before ever using HLT.
    firmware_table=old;
    __asm__ volatile("lidt %0"::"m"(native_table):"memory");
    UINT64 start=ticks();clock_arm(hz/500);
    __asm__ volatile("sti":::"memory");
    while(!clock_irqs&&ticks()-start<hz/10)__asm__ volatile("pause");
    clock_arm(0);
    if(!clock_irqs){
        __asm__ volatile("cli;lidt %0"::"m"(firmware_table):"memory");
        return;
    }
    clock_ready=1;
    // APs enter the 64-bit code segment (selector 24) before LIDT.
    for(unsigned k=0;k<3;k++){
        volatile UINT32 *p=speed_pages[k];
        UINT32 base=(UINT32)(UINTN)p;
        for(unsigned j=32;j<256;j++)
            set_gate(ap_vectors[k][j],24,base+(j==VECTOR_CLOCK?0x800:j==255?0x850:0x810));
        TablePtr idtr={sizeof(ap_vectors[k])-1,(UINTN)ap_vectors[k]};
        cp((UINT8 *)p+0x250,(UINT8 *)&idtr,sizeof(idtr));
        p[0x218/4]=tsc_mode?2:1;
        p[0x21c/4]=lapic_hz;
    }
}
#endif
