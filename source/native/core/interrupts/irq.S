# 64-bit interrupt stubs. Only counters and EOI. Network, screen and
# storage always stay outside interrupt context.
.text
.globl wifi_vector,audio_vector,usb_vector,nv_vector,clock_vector,ether_vector,other_vector,spurious_vector
clock_vector:
    incq clock_irqs(%rip)
    jmp .Leoi
wifi_vector:
    incq wifi_irqs(%rip)
    jmp .Leoi
audio_vector:
    incq audio_irqs(%rip)
    jmp .Leoi
usb_vector:
    incq usb_irqs(%rip)
    jmp .Leoi
nv_vector:
    incq nv_irqs(%rip)
    jmp .Leoi
ether_vector:
    incq ether_irqs(%rip)
    jmp .Leoi
other_vector:
    incq other_irqs(%rip)
.Leoi:
    push %rax
    push %rcx
    push %rdx
    xorl %eax,%eax
    cmpl $0,irq_x2(%rip)
    je .Lmmio
    movl $0x80b,%ecx
    xorl %edx,%edx
    wrmsr
    jmp .Ldone
.Lmmio:
    movl $0xfee000b0,%ecx
    movl %eax,(%rcx)
.Ldone:
    pop %rdx
    pop %rcx
    pop %rax
spurious_vector:
    iretq
.section .note.GNU-stack,"",@progbits
