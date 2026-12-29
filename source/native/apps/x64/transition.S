// The only supervisor code in the temporary address space. No C calls,
// indirect branches or memory references through app-controlled registers.
// The private TSS supplies RSP0 at the end of the transition page.
.text
.p2align 4
.globl nx_enter,nx_vectors,nx_end
nx_enter:
    pushq %rbx
    pushq %rbp
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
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
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rbp
    popq %rdi
    popq %rsi
    popq %rdx
    popq %rcx
    popq %rbx
    popq %rax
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
    pushq %rax
    pushq %rbx
    pushq %rcx
    pushq %rdx
    pushq %rsi
    pushq %rdi
    pushq %rbp
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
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
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx
    ret
nx_end:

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
