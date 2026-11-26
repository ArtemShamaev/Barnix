/* Interrupt entry for the PIC lines, the Local APIC timer and the APIC
 * spurious vector. Each handler saves what it touches and irets: it counts a
 * tick and acknowledges, nothing else, so it may fire anywhere (kernel,
 * native programs, the Linux kernel side). */
.section .text

/* IRQ n on the PIC: only IRQ0 (PIT fallback) ticks. 7 and 15 can be spurious:
 * no EOI for the line itself then (a spurious 15 still needs the master's). */
.macro PIC_IRQ n
irq_stub_\n:
    pushl %eax
.if \n == 0
    incl irq_tick_count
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
9:  popl %eax
    iret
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
    pushl %eax
    incl irq_tick_count
    movl irq_lapic_eoi, %eax
    testl %eax, %eax
    jz 1f
    movl $0, (%eax)
    popl %eax
    iret
1:  pushl %ecx
    pushl %edx
    xorl %eax, %eax
    xorl %edx, %edx
    movl $0x80b, %ecx
    wrmsr
    popl %edx
    popl %ecx
    popl %eax
    iret

/* The timer in the kernel's own table: irq_timer_kernel counts, acknowledges
 * and may stop the native program that runs (its code was interrupted). */
.global irq_kernel_timer
irq_kernel_timer:
    pusha
    cld
    movl %esp, %eax
    pushl %eax
    call irq_timer_kernel
    addl $4, %esp
    testl %eax, %eax
    jnz elf_abort
    popa
    iret

/* Spurious APIC interrupt: no EOI. */
.global irq_spurious_stub
irq_spurious_stub:
    iret

.section .rodata
.global irq_pic_stubs
irq_pic_stubs:
    .long irq_stub_0, irq_stub_1, irq_stub_2, irq_stub_3
    .long irq_stub_4, irq_stub_5, irq_stub_6, irq_stub_7
    .long irq_stub_8, irq_stub_9, irq_stub_10, irq_stub_11
    .long irq_stub_12, irq_stub_13, irq_stub_14, irq_stub_15

.section .bss
.align 4
.global irq_tick_count, irq_lapic_eoi
irq_tick_count: .long 0
irq_lapic_eoi: .long 0
.section .note.GNU-stack,"",@progbits
