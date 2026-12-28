# SysV x86-64. The console is synchronous and has a private 8 MiB stack.
.text
.globl on_stack
.type on_stack,@function
on_stack:
    push %r12
    mov %rsp,%r12
    mov %rcx,%rsp
    call console_run
    mov %r12,%rsp
    pop %r12
    ret
.section .note.GNU-stack,"",@progbits
