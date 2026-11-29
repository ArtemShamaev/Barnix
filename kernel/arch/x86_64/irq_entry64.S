/* x86_64 interrupt entry for the PIC lines: IRQ0 (the 8254 timer) counts a
 * tick; every line gets its end-of-interrupt. The handlers touch only RAX
 * and return, so they may fire anywhere. 7 and 15 can be spurious: no EOI
 * for the line itself then (a spurious 15 still needs the master's). */
.section .text
.code64
.macro PIC_IRQ n
irq_stub_\n:
    push %rax
.if \n == 0
    incl irq_tick_count(%rip)
.endif
.if \n == 7
    movb $0x0b, %al
    outb %al, $0x20
    inb $0x20, %al
    testb $0x80, %al
    jz 9f
.endif
.if \n == 15
    movb $0x0b, %al
    outb %al, $0xa0
    inb $0xa0, %al
    testb $0x80, %al
    jz 8f
.endif
.if \n >= 8
    movb $0x20, %al
    outb %al, $0xa0
.endif
8:  movb $0x20, %al
    outb %al, $0x20
9:  pop %rax
    iretq
.endm
PIC_IRQ 0
PIC_IRQ 1
PIC_IRQ 2
PIC_IRQ 3
PIC_IRQ 4
PIC_IRQ 5
PIC_IRQ 6
PIC_IRQ 7
PIC_IRQ 8
PIC_IRQ 9
PIC_IRQ 10
PIC_IRQ 11
PIC_IRQ 12
PIC_IRQ 13
PIC_IRQ 14
PIC_IRQ 15

/* Local APIC timer: EOI through the MMIO register, or the x2APIC MSR when
 * irq_lapic_eoi is zero. */
.global irq_lapic_timer
irq_lapic_timer:
    push %rax
    incl irq_tick_count(%rip)
    mov irq_lapic_eoi(%rip), %rax
    test %rax, %rax
    jz 1f
    movl $0, (%rax)
    pop %rax
    iretq
1:  push %rcx
    push %rdx
    xor %eax, %eax
    xor %edx, %edx
    mov $0x80b, %ecx
    wrmsr
    pop %rdx
    pop %rcx
    pop %rax
    iretq

/* Spurious APIC interrupt: no EOI. */
.global irq_spurious_stub
irq_spurious_stub:
    iretq

.section .rodata
.align 8
.global irq_pic_stubs
irq_pic_stubs:
    .quad irq_stub_0, irq_stub_1, irq_stub_2, irq_stub_3
    .quad irq_stub_4, irq_stub_5, irq_stub_6, irq_stub_7
    .quad irq_stub_8, irq_stub_9, irq_stub_10, irq_stub_11
    .quad irq_stub_12, irq_stub_13, irq_stub_14, irq_stub_15

.section .bss
.align 4
.global irq_tick_count, irq_lapic_eoi
irq_tick_count: .long 0
.align 8
irq_lapic_eoi: .quad 0
.section .note.GNU-stack,"",@progbits
