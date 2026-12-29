#include "../interrupts/vectors.h"
#include "page.h"
# Interrupts can land inside C with any register values and a high stack.
# Resolve this AP's page from RIP. No vector state is touched by these stubs.
.org speed_start+AP_CLOCK_STUB
    incl .Lpage+AP_TIMER_COUNT(%rip)
    jmp .Lap_eoi
.org speed_start+AP_EOI_STUB
.Lap_eoi:
    push %rax
    push %rcx
    push %rdx
    xorl %eax,%eax
    cmpl $0,.Lpage+AP_X2APIC(%rip)
    je .Lack_mmio
    movl $0x80b,%ecx
    xorl %edx,%edx
    wrmsr
    jmp .Lpop
.Lack_mmio:
    movl $0xfee000b0,%ecx
    movl %eax,(%rcx)
.Lpop:
    pop %rdx
    pop %rcx
    pop %rax
.org speed_start+AP_SPURIOUS_STUB,0x90
    iretq
.org speed_start+AP_QUEUE_STUB
    # Only the higher-priority timer may nest before the queue EOI.
    sti
    incl .Lpage+AP_QUEUE_IRQ(%rip)
    cli
    jmp .Lap_eoi
# ECX = x2APIC index, EAX = value. All three APs use this same routine.
.Llocal_write:
    cmpl $0,AP_X2APIC(%rsi)
    je .Llocal_mmio
    xorl %edx,%edx
    wrmsr
    ret
.Llocal_mmio:
    shll $4,%ecx
    addl $0xfedf8000,%ecx
    movl %eax,(%rcx)
    ret
.Lclock_init:
    cmpl $0,AP_TIMER_MODE(%rsi)
    je .Lclock_ret
    lidt AP_IDTR(%rsi)
    movl $0x1b,%ecx
    rdmsr
    andl $0x400,%eax
    movl %eax,AP_X2APIC(%rsi)
    movl $0x808,%ecx
    movl $0xd0,%eax
    call .Llocal_write
    movl $0x80f,%ecx
    movl $0x1ff,%eax
    call .Llocal_write
    movl $0x83e,%ecx
    movl $3,%eax
    call .Llocal_write
    movl $0x832,%ecx
    movl $VECTOR_CLOCK,%eax
    cmpl $2,AP_TIMER_MODE(%rsi)
    jne .Lset_lvt
    orl $0x40000,%eax
.Lset_lvt:
    call .Llocal_write
    mfence
    # Start a short one-shot so the BSP can verify delivery on every AP.
    call .Lprobe_alarm
    sti
    # The BSP checks delivery while siblings start. Work and idle can
    # begin immediately. The probe is the only alarm until verification.
.Lclock_ret:
    ret
# Bootstrap probe only. The worker queue owns all later deadlines.
.Lprobe_alarm:
    cmpl $2,AP_TIMER_MODE(%rsi)
    jne .Lcount
    movq JOB_CLOCK(%rsi),%rcx
    shrq $10,%rcx
    rdtsc
    shlq $32,%rdx
    orq %rdx,%rax
    addq %rcx,%rax
    movq %rax,%rdx
    shrq $32,%rdx
    movl $0x6e0,%ecx
    wrmsr
    ret
.Lcount:
    movl AP_LAPIC_HZ(%rsi),%eax
    shrl $10,%eax
    movl $0x838,%ecx
    jmp .Llocal_write

# A published reply wakes the boot core. Never spin on a busy ICR.
# The absolute request timeout remains armed if delivery is unavailable.
.Lnotify:
    cmpl $0,AP_TIMER_MODE(%rsi)
    je .Lclock_ret
    movl AP_BSP_ID(%rsi),%edx
    cmpl $0,AP_X2APIC(%rsi)
    je .Lnotify_mmio
    movl $0x830,%ecx
    movl $VECTOR_WORKER,%eax
    mfence
    lfence
    wrmsr
    ret
.Lnotify_mmio:
    movl $0xfee00300,%ecx
    testl $0x1000,(%rcx)
    jnz .Lclock_ret
    shll $24,%edx
    movl %edx,16(%rcx)
    movl $VECTOR_WORKER,(%rcx)
    ret
