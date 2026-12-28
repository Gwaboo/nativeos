# Included in each SIPI page. The worker has its own 32-bit interrupt table.
# Only timed work arms a deadline. There is no background periodic tick.
.org speed_start+0x800
    push %eax
    movl %esp,%eax
    andl $-4096,%eax
    incl 0x220(%eax)
    pop %eax
.org speed_start+0x810,0x90
    push %eax
    push %ecx
    push %edx
    xorl %eax,%eax
    movl %esp,%ecx
    andl $-4096,%ecx
    cmpl $0,0x224(%ecx)
    je .Lack_mmio
    movl $0x80b,%ecx
    xorl %edx,%edx
    wrmsr
    jmp .Lpop
.Lack_mmio:
    movl %eax,0xfee000b0
.Lpop:
    pop %edx
    pop %ecx
    pop %eax
.org speed_start+0x840,0x90
    iret
# ECX = x2APIC index, EAX = value. All three APs use this same routine.
.Llocal_write:
    cmpl $0,0x224(%esi)
    je .Llocal_mmio
    xorl %edx,%edx
    wrmsr
    ret
.Llocal_mmio:
    shll $4,%ecx
    movl %eax,0xfedf8000(%ecx)
    ret
.Lclock_init:
    cmpl $0,0x218(%esi)
    je .Lclock_ret
    lidt 0x210(%esi)
    movl $0x1b,%ecx
    rdmsr
    andl $0x400,%eax
    movl %eax,0x224(%esi)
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
    movl $0xe0,%eax
    cmpl $2,0x218(%esi)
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
    cmpl $0,0x220(%esi)
    jne .Lclock_ret
    rdtsc
    subl %ebp,%eax
    cmpl $35000000,%eax
    jb .Lprobe
.Lclock_ret:
    ret
# Program a 1-s benchmark deadline, or a short probe when EBX=1.
.Larm:
    cmpl $2,0x218(%esi)
    jne .Lcount
    movl 0x208(%esi),%eax
    movl 0x20c(%esi),%edx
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
    movl 0x21c(%esi),%eax
    testl %ebx,%ebx
    jz .Linit_count
    shrl $10,%eax
.Linit_count:
    movl $0x838,%ecx
    jmp .Llocal_write
.Ljob_timer:
    cmpl $0,0x218(%esi)
    je .Lclock_ret
    movl 0x284(%esi),%eax
    cmpl %eax,0x228(%esi)
    je .Lclock_ret
    movl %eax,0x228(%esi)
    cmpb $3,%al
    jne .Lcancel
    movl 0x220(%esi),%eax
    movl %eax,0x22c(%esi)
    xorl %ebx,%ebx
    jmp .Larm
.Lcancel:
    xorl %eax,%eax
    cmpl $2,0x218(%esi)
    jne .Linit_count
    movl $0x6e0,%ecx
    xorl %edx,%edx
    wrmsr
    ret
