// One SysV entry for NX64 programs, drivers and window callbacks.
// The last four arguments are the window ABI. Plain entries take none.
#include "address.h"
.text
.p2align 4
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
    // CR3 reloads can retain global host translations. Invalidate only
    // the three ranges where a clone can replace an identity mapping.
.macro invalidate first,last
    movl $\first,%eax
1:
    invlpg (%rax)
    addl $4096,%eax
    cmpl $\last,%eax
    jb 1b
.endm
#define NX_INVALIDATE(a,b) invalidate (a),(b) ;
    NX_SLOTS(NX_INVALIDATE)
#undef NX_INVALIDATE
    movq %rdi,%r13
    movq %rdx,%rdi
    movq %rcx,%rsi
    movq %r8,%rdx
    movq %r9,%rcx
    movl $NX_TOP,%esp
    pushq nx_host_flags(%rip)
    popfq
    sti
    call *%r13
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
