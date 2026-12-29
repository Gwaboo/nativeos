# 64-bit interrupt stubs. Only counters and EOI. Network, screen and
# storage always stay outside interrupt context.
.text
.globl wifi_vector,audio_vector,usb_vector,nv_vector,clock_vector,ether_vector,other_vector,spurious_vector
clock_vector:
    incq clock_irqs(%rip)
    jmp .Leoi
# Device vectors share one priority class. Keep their in-service bit
# until IF is clear again. Only the higher clock class may nest here.
.macro device name
\name\()_vector:
    sti
    incq \name\()_irqs(%rip)
    jmp .Ldefer
.endm
.globl worker_vector
device worker
device wifi
device audio
device usb
device nv
ether_vector:
    sti
    incq ether_irqs(%rip)
#ifdef NATIVE_VM_TEST
    # The instrumented VM keeps this window open for a real timer IRQ.
    # Record success before EOI, never after returning to the test.
    cmpl $1,vm_nest(%rip)
    jne .Ldefer
    push %rcx
    push %rax
    movq clock_irqs(%rip),%rax
    movl $1000000,%ecx
.Lprobe:
    cmpq clock_irqs(%rip),%rax
    jne .Lnested
    pause
    loop .Lprobe
    jmp .Lendprobe
.Lnested:
    movl $2,vm_nest(%rip)
.Lendprobe:
    pop %rax
    pop %rcx
#endif
.Ldefer:
    movl $1,device_pending(%rip)
    cmpl $0,irq_waiting(%rip)
    jne .Lmasked
    incq foreground_irqs(%rip)
.Lmasked:
    cli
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
