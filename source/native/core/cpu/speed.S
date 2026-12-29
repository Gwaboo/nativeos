# One SIPI page per idle sibling. No shared stack or firmware calls.
# Page-relative offsets are identical on all three APs. The BSP fills in
# the GDTR and far pointer before leaving firmware. Each local timer has a private 64-bit IDT.
#include "../interrupts/vectors.h"
#include "page.h"
.text
.balign 16
.global speed_start,speed_end
.code16
speed_start:
.Lpage:
    cli
    cld
    mov %cs,%ax
    mov %ax,%ds
    movzwl %ax,%esi
    shll $4,%esi
    lgdtl AP_GDTR
    mov %cr0,%eax
    andl $0x9fffffff,%eax
    orl $1,%eax
    mov %eax,%cr0
    ljmpl *AP_FAR32
.org speed_start+AP_ENTRY32
.code32
    movw $16,%ax
    movw %ax,%ds
    movw %ax,%es
    movw %ax,%ss
    leal 4096(%esi),%esp
    movl $1,%eax
    cpuid
    shrl $24,%ebx
    cmpl %ebx,AP_EXPECTED_ID(%esi)
    jne .Labort
    mov %ebx,AP_ID(%esi)
    call .Lpat
    # A low PML4 mirrors the boot CPU's active mappings. Enable PAE,
    # OSFXSR and OSXMMEXCPT before entering the shared x86-64 image.
    movl %cr4,%eax
    orl $0x620,%eax
    movl %eax,%cr4
    movl AP_PML4(%esi),%eax
    movl %eax,%cr3
    movl $0xc0000080,%ecx
    rdmsr
    orl $0x100,%eax
    orl AP_NX(%esi),%eax
    wrmsr
    movl %cr0,%eax
    andl $-13,%eax
    orl $0x80010022,%eax
    movl %eax,%cr0
    ljmpl *AP_FAR64(%esi)
.Labort:
    hlt
    jmp .Labort
# Set the same PAT as the BSP before any worker can run. Paging is
# disabled on the secondary processors, so no translations are live.
.Lpat:
    movl AP_PAT(%esi),%eax
    movl (AP_PAT+4)(%esi),%edx
    movl %eax,%ecx
    orl %edx,%ecx
    jz .Lpat_done
    movl $0x277,%ecx
    wrmsr
    rdmsr
    cmpl AP_PAT(%esi),%eax
    jne .Labort
    cmpl (AP_PAT+4)(%esi),%edx
    jne .Labort
.Lpat_done:
    ret
.org speed_start+AP_GDTR
    .word 31
    .long 0
.org speed_start+AP_FAR32
    .long 0
    .word 8
.org speed_start+AP_GDT
    .quad 0
    .quad 0x00cf9b000000ffff
    .quad 0x00cf93000000ffff
    .quad 0x00af9b000000ffff
.org speed_start+AP_ENTRY64
.code64
    movl %esi,%r12d
    movq AP_STACK(%r12),%rsp
    movq %r12,%rdi
    call *AP_ENTER(%r12)
    movq %r12,%rsi
    call .Lclock_init
    xorl %r15d,%r15d
    movl $1,%eax
    cpuid
    # R13D = MWAIT hint or -1 (IPI + HLT without MONITOR).
    movl $-1,%r13d
    test $8,%ecx
    jz .Lapply
    movl $5,%eax
    xorl %ecx,%ecx
    cpuid
    # MONITOR must cover the entire mailbox through AP_QUEUE_REQ.
    movzwl %ax,%eax
    cmpl $AP_MONITOR_BYTES,%eax
    jb .Lapply
    xorl %r13d,%r13d
    testl $0xf000,%edx
    jz .Lapply
    movl $0x20,%r13d
.Lapply:
    movl AP_SPEED(%rsi),%ebp
    movl %ebp,%ebx
    andl $255,%ebx
    # Only the two verified hardware modes may touch performance MSRs.
    # The VM fixture uses mode 3 to exercise mailbox delivery alone.
    cmpl $8,%ebx
    jb .Lunconfirmed
    cmpl $31,%ebx
    ja .Lunconfirmed
    movl AP_SPEED_MODE(%rsi),%edi
    cmpl $3,%edi
    je .Lack
    cmpl $1,%edi
    je .Llegacy
    cmpl $2,%edi
    jne .Lunconfirmed
    # Speed Shift on this package. Set min, max and desired to one level,
    # leave the energy preference and activity window unchanged.
    movl $0x774,%ecx
    rdmsr
    andl $0xff000000,%eax
    andl $0xfffffbff,%edx
    imull $0x10101,%ebx,%ebx
    orl %ebx,%eax
    wrmsr
    rdmsr
    andl $0xffffff,%eax
    cmpl %ebx,%eax
    jne .Lunconfirmed
    movzbl %al,%ebx
    jmp .Lack
.Llegacy:
    movl $0x199,%ecx
    rdmsr
    andl $0xffff00ff,%eax
    andl $0xfffffffe,%edx
    cmpl $8,%ebx
    jne .Lturbo
    orl $1,%edx
.Lturbo:
    shll $8,%ebx
    orl %ebx,%eax
    movl %edx,%edi
    wrmsr
    rdmsr
    xorl %edi,%edx
    testb $1,%dl
    jne .Lunconfirmed
    movzbl %ah,%ebx
    cmpb %bl,%bpl
    je .Lack
.Lunconfirmed:
    # Acknowledge receipt with no confirmed ratio. Outstanding I/O and
    # local timers must still run if a frequency request was rejected.
    xorl %ebx,%ebx
.Lack:
    movl %ebx,AP_RATIO(%rsi)
    movl %r13d,AP_HINT(%rsi)
    movl %ebp,AP_ACK(%rsi)
    movl AP_QUEUE_DONE(%rsi),%ebx
    call .Lnotify
.Lwork:
    # One snapshot covers both timer and device IRQs across worker_step.
    movq AP_TIMER_COUNT(%rsi),%r14
    movq %r12,%rdi
    call *AP_STEP(%r12)
    movq %r12,%rsi
    cmpl JOB_ACK(%rsi),%r15d
    jne .Lreply
    cmpl AP_QUEUE_DONE(%rsi),%ebx
    je .Lcheck_speed
.Lreply:
    movl AP_QUEUE_DONE(%rsi),%ebx
    movl JOB_ACK(%rsi),%r15d
    pushq %rax
    call .Lnotify
    popq %rax
.Lcheck_speed:
    cmpl %ebp,AP_SPEED(%rsi)
    jne .Lapply
    # worker_step stays runnable for a job or any queued local deadline.
    # Still accept a speed change before starting the next turn.
    test %eax,%eax
    jne .Lwork
    # Check after MONITOR, with IRQs masked through the STI/sleep pair.
    # This closes the IRQ-before-idle race even on CPUs whose own writes
    # to the monitored line do not break MWAIT.
    cli
    cmpl $-1,%r13d
    je .Lrecheck
    leaq AP_SPEED(%rsi),%rax
    xorl %ecx,%ecx
    xorl %edx,%edx
    monitor
.Lrecheck:
    cmpl %ebp,AP_SPEED(%rsi)
    jne .Lspeed_pending
    movl JOB_REQUEST(%rsi),%eax
    cmpl JOB_ACK(%rsi),%eax
    jne .Lpending
    movl AP_QUEUE_REQ(%rsi),%eax
    cmpl AP_QUEUE_ACK(%rsi),%eax
    jne .Lpending
    cmpq AP_TIMER_COUNT(%rsi),%r14
    jne .Lpending
    cmpl $-1,%r13d
    je .Lhalt
    movl %r13d,%eax
    sti
    mwait
    jmp .Lwork
.Lhalt:
    sti
    hlt
    jmp .Lwork
.Lspeed_pending:
    sti
    jmp .Lapply
.Lpending:
    sti
    jmp .Lwork
#include "apclock.S"
speed_end:
.section .note.GNU-stack,"",@progbits
