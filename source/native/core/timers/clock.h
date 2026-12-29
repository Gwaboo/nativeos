// One-shot timers. On CPUs with TSC deadline, program an absolute timestamp.
// QEMU TCG uses a local APIC countdown calibrated against the same TSC.
// See Intel SDM vol. 3A, Local APIC timer and interrupt delivery.
#ifndef LAB_CLOCK_H
#define LAB_CLOCK_H
#include "../interrupts/vectors.h"
#include "timer.h"
typedef struct __attribute__((packed)){UINT16 limit;UINT64 base;} TablePtr;
static UINT32 bsp_vectors[256][4] __attribute__((aligned(16)));
static UINT32 ap_vectors[3][256][4] __attribute__((aligned(16)));
static TablePtr native_table,firmware_table;
volatile UINT32 device_pending,irq_waiting;
volatile UINT64 irq_stamp;
static uint32_t irq_sleep_state=IRQ_SLEEP;
volatile UINT64 foreground_irqs;
static UINT64 naps,nap_ticks,empty_waits;
extern void worker_vector(void),wifi_vector(void),audio_vector(void),usb_vector(void),nv_vector(void),clock_vector(void),ether_vector(void),other_vector(void),spurious_vector(void);
volatile UINT64 worker_irqs,wifi_irqs,audio_irqs,usb_irqs,nv_irqs,clock_irqs,ether_irqs,other_irqs;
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
static inline void clock_deadline(UINT64 when){
    __asm__ volatile("wrmsr"::"c"(0x6e0u),"a"((UINT32)when),"d"((UINT32)(when>>32)):"memory");
}
#include "alarm.h"
static int interrupts_enabled(void){
    UINT64 flags;
    __asm__ volatile("pushfq;popq %0":"=r"(flags)::"memory");
    return !!(flags&512);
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
    if(device_pending)goto out;
    UINT64 now=ticks();
    if(now-start>=delay)goto out;
    UINT64 when=start+delay;
    // Share the alarm with a parked device owner. Never sleep over an
    // earlier callback, even if it fell due while preparing to halt.
    if(timers.head&&tick_before(timers.head->due,when)){
        when=timers.head->due;
        if(!tick_before(now,when))goto out;
    }
    // Recheck after programming, with interrupts still masked.
    if(!clock_armed(when))when=clock_until(now,when);
    if(tick_before(ordered_time(),when)){
        irq_waiting=irq_sleep_state;
        __asm__ volatile("sti;hlt;cli":::"memory");
        // IF is clear until the pair is consumed. A pure device wake
        // cannot reuse a timestamp from a previous halt.
        if(__builtin_expect(irq_waiting==IRQ_STAMPED,0)){
            uint64_t resumed=ordered_time();
            store_gap(&timed_sample.late,resumed-irq_stamp);
            if(timed_sample.late.count==GAP_SAMPLES)irq_sleep_state=IRQ_SLEEP;
        }
        irq_waiting=0;
        slept=1;
    }
    // An absolute TSC alarm survives an early device wake. A borrowed
    // deadline or a calibrated countdown may still need restoration.
    if(!tsc_mode||!timers.head||timers.head->due!=when)timer_rearm();
out:
    device_pending=0;
    __asm__ volatile("sti":::"memory");
    return slept;
}
static int clock_delivered(void *ctx){
    (void)ctx;
    return clock_irqs!=0;
}
static UINT64 calibration_start;
static void clock_proof(void){
    apic_write(0x320,VECTOR_CLOCK|(tsc_mode?0x40000:0));
    fence();
    __asm__ volatile("lidt %0"::"m"(native_table):"memory");
    UINT64 start=ordered_time();
    clock_until(start,start+ticks_us(10));
    __asm__ volatile("sti":::"memory");
}
// Core 0 must be able to sleep even if this board has no eligible APs or
// frequency controls. Overlap the first alarm or calibration with display
// and device discovery. IF stays clear until the Native IDT is installed.
static void clock_begin(void){
    CpuId cpu=cpu_leaf(1,0);
    if((cpu.d&0x220)!=0x220)return; // MSR and local APIC
    UINT64 base=cpu_counter(0x1b);
    if((base&0x900)!=0x900||(base&~0xfffULL)!=0xfee00000)return;
    wide_apic=(base>>10)&1;
    local_apic=(volatile UINT32 *)(UINTN)0xfee00000;
    TablePtr old; UINT16 cs;
    __asm__ volatile("sidt %0;mov %%cs,%1":"=m"(old),"=r"(cs));
    if(!cs||!old.base||old.limit<511)return;
    cp((UINT8 *)bsp_vectors,(UINT8 *)(UINTN)old.base,512);
    for(unsigned i=32;i<256;i++)bsp_gate(i,cs,other_vector);
    bsp_gate(VECTOR_CLOCK,cs,clock_vector);
    bsp_gate(VECTOR_WORKER,cs,worker_vector);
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
    tsc_mode=!!(cpu.c&(1u<<24));
    apic_write(0x320,0x10000|VECTOR_CLOCK);
    apic_write(0x380,0);
    firmware_table=old;
    if(tsc_mode)clock_proof();
    else{
        apic_write(0x3e0,3); // divide by 16
        calibration_start=ordered_time();
        apic_write(0x380,0xffffffff);
    }
}
static void clock_prepare(void){
    if(!native_table.base)return;
    if(!tsc_mode){
        UINT64 n=0xffffffffu-apic_read(0x390);
        UINT64 dt=ordered_time()-calibration_start;
        apic_write(0x380,0);
        if(!dt||n<100||n>UINT64_MAX/TSC_MAX_HZ)return;
        UINT64 rate=n*hz/dt;
        if(!rate||rate>1000000000u)return;
        lapic_hz=(UINT32)rate;
        clock_proof();
    }
    // HLT is safe only after proof. On a deadline CPU the probe normally
    // arrived during the first frame, so no extra clock read is needed.
    if(!clock_irqs)io_probe(clock_delivered,NULL,NULL,ticks()+ticks_ms(100),hz);
    clock_disarm();
    if(!clock_irqs){
        __asm__ volatile("cli;lidt %0"::"m"(firmware_table):"memory");
        return;
    }
    clock_ready=1;
}
static void worker_clocks(void){
    UINT32 bsp=cpu_leaf(1,0).b>>24;
    // APs enter the 64-bit code segment (selector 24) before LIDT.
    for(unsigned k=0;k<3;k++){
        volatile UINT32 *p=speed_pages[k];
        UINT32 base=(UINT32)(UINTN)p;
        for(unsigned j=32;j<256;j++)
            set_gate(ap_vectors[k][j],24,base+(j==VECTOR_CLOCK?0x800:j==255?0x850:0x810));
        TablePtr idtr={sizeof(ap_vectors[k])-1,(UINTN)ap_vectors[k]};
        cp((UINT8 *)p+0x250,(UINT8 *)&idtr,sizeof(idtr));
        p[0x210/4]=bsp;
        p[0x218/4]=tsc_mode?2:1;
        p[0x21c/4]=lapic_hz;
    }
}
#endif
