// Shared SysV entry. Save the host stack and flags, call the image on
// its own stack, then restore the caller. All images use the same map.
.text
.p2align 4
.globl nx_enter_shared
.type nx_enter_shared,@function
nx_enter_shared:
    pushq %rbx
    pushq %rbp
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    pushfq
    movq %rsp,nx_host_rsp(%rip)
    cli
    movq %rsi,%rsp
    movq %rdi,%r13
    movq %rdx,%rdi
    movq %rcx,%rsi
    movq %r8,%rdx
    movq %r9,%rcx
    sti
    call *%r13
    cli
    movq nx_host_rsp(%rip),%rsp
    popfq
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx
    ret
.size nx_enter_shared,.-nx_enter_shared

.section .data
.balign 8
nx_host_rsp: .quad 0
.text
