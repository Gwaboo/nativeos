# One SIPI page per idle sibling. No shared stack or firmware calls.
# Page-relative offsets are identical on all three APs. The BSP fills in
# the GDTR and far pointer before leaving firmware. Each local timer has a private 64-bit IDT.
#include "../interrupts/vectors.h"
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
    lgdtl 0x1b0
    mov %cr0,%eax
    andl $0x9fffffff,%eax
    orl $1,%eax
    mov %eax,%cr0
    ljmpl *0x1b8
.org speed_start+0x40
.code32
    movw $16,%ax
    movw %ax,%ds
    movw %ax,%es
    movw %ax,%ss
    leal 4096(%esi),%esp
    movl $1,%eax
    cpuid
    shrl $24,%ebx
    cmpl %ebx,0x200(%esi)
    jne .Labort
    mov %ebx,0x308(%esi)
    call .Lpat
    # A low PML4 mirrors the boot CPU's active mappings. Enable PAE,
    # OSFXSR and OSXMMEXCPT before entering the shared x86-64 image.
    movl %cr4,%eax
    orl $0x620,%eax
    movl %eax,%cr4
    movl 0x230(%esi),%eax
    movl %eax,%cr3
    movl $0xc0000080,%ecx
    rdmsr
    orl $0x100,%eax
    orl 0x234(%esi),%eax
    wrmsr
    movl %cr0,%eax
    andl $-13,%eax
    orl $0x80010022,%eax
    movl %eax,%cr0
    ljmpl *0x238(%esi)
.Labort:
    hlt
    jmp .Labort
# Set the same PAT as the BSP before any worker can run. Paging is
# disabled on the secondary processors, so no translations are live.
.Lpat:
    movl 0x240(%esi),%eax
    movl 0x244(%esi),%edx
    movl %eax,%ecx
    orl %edx,%ecx
    jz .Lpat_done
    movl $0x277,%ecx
    wrmsr
    rdmsr
    cmpl 0x240(%esi),%eax
    jne .Labort
    cmpl 0x244(%esi),%edx
    jne .Labort
.Lpat_done:
    ret
.org speed_start+0x1b0
    .word 31
    .long 0
    .word 0
    .long 0
    .word 8
    .word 0
    .quad 0
    .quad 0x00cf9b000000ffff
    .quad 0x00cf93000000ffff
    .quad 0x00af9b000000ffff
.org speed_start+0x400
.code64
    movl %esi,%r12d
    movq 0x248(%r12),%rsp
    movq %r12,%rdi
    call *0x260(%r12)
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
    xorl %r13d,%r13d
    testl $0xf000,%edx
    jz .Lapply
    movl $0x20,%r13d
.Lapply:
    movl 0x280(%rsi),%ebp
    movl %ebp,%ebx
    andl $255,%ebx
    cmpl $8,%ebx
    jb .Lstop
    cmpl $31,%ebx
    ja .Lstop
    cmpl $0,0x204(%rsi)
    je .Lack
    cmpl $2,0x204(%rsi)
    jne .Llegacy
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
    jne .Lstop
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
    wrmsr
    rdmsr
    movzbl %ah,%ebx
.Lack:
    movl %ebx,0x304(%rsi)
    movl %r13d,0x30c(%rsi)
    movl %ebp,0x300(%rsi)
    call .Lnotify
.Lwork:
    movl AP_TIMER_COUNT(%rsi),%r14d
    movq %r12,%rdi
    call *0x268(%r12)
    movq %r12,%rsi
    cmpl 0x344(%rsi),%r15d
    je .Lcheck_speed
    movl 0x344(%rsi),%r15d
    pushq %rax
    call .Lnotify
    popq %rax
.Lcheck_speed:
    cmpl %ebp,0x280(%rsi)
    jne .Lapply
    # worker_step stays runnable for a job or any queued local deadline.
    # Still accept a speed change before starting the next turn.
    test %eax,%eax
    jne .Lwork
    cmpl $-1,%r13d
    je .Lhalt
.Lwait:
    leaq 0x280(%rsi),%rax
    xorl %ecx,%ecx
    xorl %edx,%edx
    monitor
    cmpl %ebp,0x280(%rsi)
    jne .Lapply
    movl 0x284(%rsi),%eax
    cmpl 0x344(%rsi),%eax
    jne .Lwork
    cmpl AP_TIMER_COUNT(%rsi),%r14d
    jne .Lwork
    movl %r13d,%eax
    mwait
    jmp .Lwork
.Lhalt:
    # Mailbox stores precede the IPI. An earlier delivery is observed by
    # the final checks, and a pending delivery wakes the STI/HLT pair.
    cli
    cmpl %ebp,0x280(%rsi)
    jne .Lspeed_pending
    movl 0x284(%rsi),%eax
    cmpl 0x344(%rsi),%eax
    jne .Lpending
    cmpl AP_TIMER_COUNT(%rsi),%r14d
    jne .Lpending
    sti
    hlt
    jmp .Lwork
.Lspeed_pending:
    sti
    jmp .Lapply
.Lpending:
    sti
    jmp .Lwork
.Lstop:
    hlt
    jmp .Lstop
#include "apclock.S"
speed_end:
.section .note.GNU-stack,"",@progbits
