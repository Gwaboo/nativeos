// The upper nibble selects the APIC priority class. The local timer
// outranks devices. Device handlers cannot preempt each other.
#ifndef NATIVE_VECTORS_H
#define NATIVE_VECTORS_H
#define VECTOR_CLOCK 0xf0
// Only the boot CPU uses the wait state. Nonzero states mark an idle IRQ.
#define IRQ_IDLE 1
#define IRQ_MEASURE 2
#define IRQ_STAMPED 3
#define VECTOR_WORKER 0xe6
#define VECTOR_QUEUE 0xe7
#define VECTOR_MODULE 0xe8
#define VECTOR_WIFI 0xe5
#define VECTOR_AUDIO 0xe4
#define VECTOR_USB 0xe3
#define VECTOR_NV 0xe2
#define VECTOR_ETHER 0xe1
#define VECTOR_SPURIOUS 0xff
#ifdef __ASSEMBLER__
// Caller saves RAX, RCX and RDX. Each core uses its own mode flag.
.macro apic_eoi mode
    xorl %eax,%eax
    cmpl $0,\mode(%rip)
    je 1f
    movl $0x80b,%ecx
    xorl %edx,%edx
    wrmsr
    jmp 2f
1:
    movl $0xfee000b0,%ecx
    movl %eax,(%rcx)
2:
.endm
#endif
#endif
