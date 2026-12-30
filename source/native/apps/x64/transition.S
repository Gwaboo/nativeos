// Trusted NX64 images run at CPL0 in a cloned kernel address space. The
// caller supplies the entry address, CR3 and stack top. Host mappings stay in
// place, so the image can reach kernel memory and hardware like any other
// ring-0 code. Interrupts stay enabled during the call.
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

// Window callbacks receive the system ABI arguments (api, self, state,
// event) in rdi, rsi, rdx and rcx. The seventh stack argument carries the
// event pointer before the switch to the image's stack.
.p2align 4
.globl nx_enter_ring0_step
nx_enter_ring0_step:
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
.Lr0s_inv:
    invlpg (%rax)
    addl $4096,%eax
    cmpl $0x460000,%eax
    jb .Lr0s_inv
    movq %rdi,%r13
    movq %rdx,%r12
    movq %rcx,%rdi
    movq %r8,%rsi
    movq %r9,%rdx
    movq 56(%rsp),%rcx
    movq %r12,%rsp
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
