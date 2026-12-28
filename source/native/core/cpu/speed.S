# One SIPI page per idle sibling. No shared stack or firmware calls.
# Page-relative offsets are identical on all three APs. The BSP fills in
# the GDTR and far pointer before leaving firmware. Each local timer has a private 32-bit IDT.
.text
.balign 16
.global speed_start,speed_end
.code16
speed_start:
    cli
    cld
    mov %cs,%ax
    mov %ax,%ds
    movzwl %ax,%esi
    shll $4,%esi
    lgdtl 0x1b0
    mov %cr0,%eax
    andl $0x9fffffff,%eax
    orl $1,%eax
    mov %eax,%cr0
    ljmpl *0x1b8
.org speed_start+0x40
.code32
    movw $16,%ax
    movw %ax,%ds
    movw %ax,%es
    movw %ax,%ss
    leal 4096(%esi),%esp
    movl $1,%eax
    cpuid
    shrl $24,%ebx
    cmpl %ebx,0x200(%esi)
    jne .Lstop
    mov %ebx,0x308(%esi)
    push %ecx
    call .Lpat
    call .Lclock_init
    pop %ecx
    # EDI = MWAIT hint or -1 (poll without MONITOR).
    movl $-1,%edi
    test $8,%ecx
    jz .Lapply
    movl $5,%eax
    xorl %ecx,%ecx
    cpuid
    xorl %edi,%edi
    testl $0xf000,%edx
    jz .Lapply
    movl $0x20,%edi
.Lapply:
    movl 0x280(%esi),%ebp
    movl %ebp,%ebx
    andl $255,%ebx
    cmpl $8,%ebx
    jb .Lstop
    cmpl $31,%ebx
    ja .Lstop
    cmpl $0,0x204(%esi)
    je .Lack
    cmpl $2,0x204(%esi)
    jne .Llegacy
    # Speed Shift on this package. Set min, max and desired to one level,
    # leave the energy preference and activity window unchanged.
    movl $0x774,%ecx
    rdmsr
    andl $0xff000000,%eax
    andl $0xfffffbff,%edx
    imull $0x10101,%ebx,%ebx
    orl %ebx,%eax
    wrmsr
    rdmsr
    andl $0xffffff,%eax
    cmpl %ebx,%eax
    jne .Lstop
    movzbl %al,%ebx
    jmp .Lack
.Llegacy:
    movl $0x199,%ecx
    rdmsr
    andl $0xffff00ff,%eax
    andl $0xfffffffe,%edx
    cmpl $8,%ebx
    jne .Lturbo
    orl $1,%edx
.Lturbo:
    shll $8,%ebx
    orl %ebx,%eax
    wrmsr
    rdmsr
    movzbl %ah,%ebx
.Lack:
    movl %ebx,0x304(%esi)
    movl %edi,0x30c(%esi)
    movl %ebp,0x300(%esi)
.Lwork:
    call .Ljob_timer
    movl %esi,%eax
    leal 0x400(%esi),%edx
    call *%edx
    cmpl %ebp,0x280(%esi)
    jne .Lapply
    test %eax,%eax
    jne .Lwork
    cmpl $-1,%edi
    jne .Lwait
    pause
    jmp .Lwork
.Lwait:
    leal 0x280(%esi),%eax
    xorl %ecx,%ecx
    xorl %edx,%edx
    monitor
    cmpl %ebp,0x280(%esi)
    jne .Lapply
    movl 0x284(%esi),%eax
    cmpl 0x344(%esi),%eax
    jne .Lwork
    movl %edi,%eax
    mwait
    jmp .Lwait
.Lstop:
    hlt
    jmp .Lstop
.org speed_start+0x1b0
    .word 23
    .long 0
    .word 0
    .long 0
    .word 8
    .word 0
    .quad 0
    .quad 0x00cf9b000000ffff
    .quad 0x00cf93000000ffff
.org speed_start+0x3a0
# Set the same PAT as the BSP before any worker can run. Paging is
# disabled on the secondary processors, so no translations are live.
.Lpat:
    movl 0x240(%esi),%eax
    movl 0x244(%esi),%edx
    movl %eax,%ecx
    orl %edx,%ecx
    jz .Lpat_done
    movl $0x277,%ecx
    wrmsr
    rdmsr
    cmpl 0x240(%esi),%eax
    jne .Lstop
    cmpl 0x244(%esi),%edx
    jne .Lstop
.Lpat_done:
    ret
.org speed_start+0x400
    .incbin WORKER_PATH
#include "apclock.S"
speed_end:
.code64
.section .note.GNU-stack,"",@progbits
