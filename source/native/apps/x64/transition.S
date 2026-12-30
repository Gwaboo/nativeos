// The only supervisor code in the temporary address space. No C calls,
// indirect branches or memory references through app-controlled registers.
// The private TSS supplies RSP0 at the end of the transition page.
#include "frame.h"
// Frame lists run from low to high addresses. Emit pushes in reverse and
// pops in order so each save and restore shares one register definition.
.macro nx_regs op, reg, tail:vararg
    .ifc \op,popq
        popq %\reg
    .endif
    .ifnb \tail
        nx_regs \op,\tail
    .endif
    .ifc \op,pushq
        pushq %\reg
    .endif
.endm
#define NX_HOST_REGS r15,r14,r13,r12,rbp,rbx
.text
.p2align 4
.globl nx_enter,nx_vectors,nx_end
nx_enter:
    nx_regs pushq,NX_HOST_REGS
    movq %rsp,0(%rdi)
    movq %cr3,%rax
    movq %rax,8(%rdi)
    movq %cr0,%rax
    movq %rax,16(%rdi)
    orq $8,%rax                     // TS: no borrowed host SIMD state
    movq %rax,%cr0
    movq %cr4,%rax
    movq %rax,24(%rdi)
    btrq $7,%rax                    // flush global translations
    btrq $16,%rax                   // no FSGSBASE
    movq %rax,%cr4
    movw %cs,32(%rdi)
    movw %ss,34(%rdi)
    movw %ds,36(%rdi)
    movw %es,38(%rdi)
    movw %fs,40(%rdi)
    movw %gs,42(%rdi)
    lgdt 48(%rdi)
    movl $40,%eax
    ltr %ax
    lidt 58(%rdi)
    movl $27,%eax
    movw %ax,%ds
    movw %ax,%es
    movw %ax,%fs
    movw %ax,%gs
    leaq 3928(%rdi),%rsp
    movq %rsi,%cr3
    nx_regs popq,NX_FRAME_REGS
    addq $8,%rsp
    iretq

// Normalize error-code and non-error-code gates to the same 21 words.
.p2align 4
nx_vectors:
.set nx_index,0
.rept 256
    .if (nx_index==8)||(nx_index>=10 && nx_index<=14)||(nx_index==17)||(nx_index==21)||(nx_index==29)||(nx_index==30)
    addq $8,%rsp
    .endif
    pushq $nx_index
    jmp .Lnx_exit
    .p2align 4
    .set nx_index,nx_index+1
.endr
.Lnx_exit:
    nx_regs pushq,NX_FRAME_REGS
    pushq $2
    popfq
    movq %rsp,%rdi
    andq $-4096,%rdi
    movq 8(%rdi),%rax
    movq %rax,%cr3
    movq 24(%rdi),%rax
    movq %rax,%cr4
    movq 16(%rdi),%rax
    movq %rax,%cr0
    movq 0(%rdi),%rsp
    movzwl 44(%rdi),%eax
    testl %eax,%eax
    jz .Lnx_host
    lgdt 88(%rdi)
    ltr %ax                         // shadow copy, never edit firmware's GDT
.Lnx_host:
    lgdt 68(%rdi)
    lidt 78(%rdi)
    movzwq 32(%rdi),%rax
    pushq %rax
    leaq .Lnx_cs(%rip),%rax
    pushq %rax
    lretq
.Lnx_cs:
    movw 34(%rdi),%ss
    movw 36(%rdi),%ds
    movw 38(%rdi),%es
    movw 40(%rdi),%fs
    movw 42(%rdi),%gs
    nx_regs popq,NX_HOST_REGS
    ret
nx_end:
.purgem nx_regs

// Copied to the app's RX return page. These ABI 1.0 leaf functions
// record requests in the app's own mailbox. The host checks the complete
// reply after return. No desktop addresses or call targets are shared.
.globl nx_user_exit,nx_user_text,nx_user_alarm,nx_user_end
nx_user_exit:
    int $128
nx_user_text:
    movl $0x420000,%eax
    cmpq %rdi,64(%rax)
    jne .Linvalid
    cmpl $96,%edx
    ja .Linvalid
    movl %edx,104(%rax)
    movl %edx,%ecx
    leaq 112(%rax),%rdi
    cld
    rep movsb
    orl $1,108(%rax)
    xorl %eax,%eax
    ret
nx_user_alarm:
    movl $0x420000,%eax
    cmpq %rdi,64(%rax)
    jne .Linvalid
    movq %rsi,96(%rax)
    orl $2,108(%rax)
    xorl %eax,%eax
    ret
.Linvalid:
    movl $-1,%eax
    ret
nx_user_end:

// Installed drivers run at CPL0 in their own cloned address space. The
// caller supplies entry, CR3 and stack top. Host pages and the kernel are
// mapped in that space; only the NX64 window is replaced.
.globl nx_enter_ring0
nx_enter_ring0:
    pushq %rbx
    pushq %rbp
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    pushfq
    popq %r11
    movq %rsp,nx_host_rsp(%rip)
    movq %r11,nx_host_flags(%rip)
    movq %cr3,%r11
    movq %r11,nx_host_cr3(%rip)
    cli
    movq %rsi,%cr3
    movl $0x400000,%eax
.Lr0_inv:
    invlpg (%rax)
    addl $4096,%eax
    cmpl $0x460000,%eax
    jb .Lr0_inv
    movq %rdx,%rsp
    pushq nx_host_flags(%rip)
    popfq
    sti
    call *%rdi
    cli
    movq nx_host_cr3(%rip),%r11
    movq %r11,%cr3
    movq nx_host_rsp(%rip),%rsp
    pushq nx_host_flags(%rip)
    popfq
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx
    ret

.section .data
.balign 8
nx_host_rsp: .quad 0
nx_host_cr3: .quad 0
nx_host_flags: .quad 0
.text
