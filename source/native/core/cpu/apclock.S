#include "../interrupts/vectors.h"
# Interrupts can land inside C with any register values and a high stack.
# Resolve this AP's page from RIP. No vector state is touched by these stubs.
.org speed_start+0x800
    incl .Lpage+0x220(%rip)
    jmp .Lap_eoi
.org speed_start+0x810
.Lap_eoi:
    push %rax
    push %rcx
    push %rdx
    xorl %eax,%eax
    cmpl $0,.Lpage+0x224(%rip)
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
.org speed_start+0x850,0x90
    iretq
# ECX = x2APIC index, EAX = value. All three APs use this same routine.
.Llocal_write:
    cmpl $0,0x224(%rsi)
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
    cmpl $0,0x218(%rsi)
    je .Lclock_ret
    lidt 0x250(%rsi)
    movl $0x1b,%ecx
    rdmsr
    andl $0x400,%eax
    movl %eax,0x224(%rsi)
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
    cmpl $2,0x218(%rsi)
    jne .Lset_lvt
    orl $0x40000,%eax
.Lset_lvt:
    call .Llocal_write
    mfence
    # Start a short one-shot so the BSP can verify delivery on every AP.
    movl $1,%ebx
    call .Larm
    sti
    # Capture the first interrupt before MWAIT. Bound the probe by TSC.
    rdtsc
    movl %eax,%ebp
.Lprobe:
    pause
    cmpl $0,0x220(%rsi)
    jne .Lclock_ret
    rdtsc
    subl %ebp,%eax
    cmpl $35000000,%eax
    jb .Lprobe
.Lclock_ret:
    ret
# Program a 1-s benchmark deadline, or a short probe when EBX=1.
.Larm:
    cmpl $2,0x218(%rsi)
    jne .Lcount
    movl 0x208(%rsi),%eax
    movl 0x20c(%rsi),%edx
    testl %ebx,%ebx
    jz .Labsolute
    shrdl $10,%edx,%eax
    shrl $10,%edx
.Labsolute:
    movl %eax,%ecx
    movl %edx,%ebx
    rdtsc
    addl %ecx,%eax
    adcl %ebx,%edx
    movl $0x6e0,%ecx
    wrmsr
    ret
.Lcount:
    movl 0x21c(%rsi),%eax
    testl %ebx,%ebx
    jz .Linit_count
    shrl $10,%eax
.Linit_count:
    movl $0x838,%ecx
    jmp .Llocal_write
.Ljob_timer:
    cmpl $0,0x218(%rsi)
    je .Lclock_ret
    movl 0x284(%rsi),%eax
    cmpl %eax,0x228(%rsi)
    je .Lclock_ret
    movl %eax,0x228(%rsi)
    cmpb $3,%al
    jne .Lcancel
    movl 0x220(%rsi),%eax
    movl %eax,0x22c(%rsi)
    xorl %ebx,%ebx
    jmp .Larm
.Lcancel:
    xorl %eax,%eax
    cmpl $2,0x218(%rsi)
    jne .Linit_count
    movl $0x6e0,%ecx
    xorl %edx,%edx
    wrmsr
    ret
