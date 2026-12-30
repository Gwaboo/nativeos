.text
#include "address.h"
.macro invalidate first,last
    movl $\first,%eax
1:
    invlpg (%rax)
    addl $4096,%eax
    cmpl $\last,%eax
    jb 1b
.endm

// SysV entry with a private stack. The shared expansion has no CR3
// access or TLB maintenance. Keep the fixed ABI isolated at assembly time.
.macro nx_entry name,fixed
.p2align 4
.globl \name
.type \name,@function
\name:
    pushq %rbx
    pushq %rbp
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    pushfq
    movq %rsp,nx_host_rsp(%rip)
    cli
.if \fixed
    movq %cr3,%r11
    movq %r11,nx_host_cr3(%rip)
    movq %rsi,%cr3
#define NX_INVALIDATE(a,b) invalidate (a),(b) ;
    NX_SLOTS(NX_INVALIDATE)
#undef NX_INVALIDATE
    movl $NX_TOP,%esp
.else
    movq %rsi,%rsp
.endif
    movq %rdi,%r13
    movq %rdx,%rdi
    movq %rcx,%rsi
    movq %r8,%rdx
    movq %r9,%rcx
    sti
    call *%r13
    cli
.if \fixed
    movq nx_host_cr3(%rip),%r11
    movq %r11,%cr3
.endif
    movq nx_host_rsp(%rip),%rsp
    popfq
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx
    ret
.size \name,.-\name
.endm
nx_entry nx_enter_shared,0
nx_entry nx_enter_ring0,1

.section .data
.balign 8
nx_host_rsp: .quad 0
nx_host_cr3: .quad 0
.text
