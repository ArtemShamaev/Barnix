/* Linux i386 programs on the 64-bit kernel: ring 3 in the 32-bit compatibility
 * segments 0x1b/0x23. System calls (int 0x80), the timer and the way into and
 * out of ring 3 build the i386 LinuxTrapFrame (68 bytes, the layout of the
 * 32-bit kernel's pusha frame) on the kernel stack, so the Linux code in
 * kernel/linux runs unchanged on a frame it already knows. The CPU frame
 * above it (RIP, CS, RFLAGS, RSP, SS: 8 bytes each) is updated from the
 * trap frame on the way back, so a task switch that rewrites the frame
 * switches the program. */
.section .text
.code64

.macro SAVE_TRAP_FRAME
    sub $72, %rsp
    movl %edi, 0(%rsp)
    movl %esi, 4(%rsp)
    movl %ebp, 8(%rsp)
    movl $0, 12(%rsp)
    movl %ebx, 16(%rsp)
    movl %edx, 20(%rsp)
    movl %ecx, 24(%rsp)
    movl %eax, 28(%rsp)
    mov %gs, %eax
    movl %eax, 32(%rsp)
    mov %fs, %eax
    movl %eax, 36(%rsp)
    mov %es, %eax
    movl %eax, 40(%rsp)
    mov %ds, %eax
    movl %eax, 44(%rsp)
    movl 72(%rsp), %eax
    movl %eax, 48(%rsp)
    movl 80(%rsp), %eax
    movl %eax, 52(%rsp)
    movl 88(%rsp), %eax
    movl %eax, 56(%rsp)
    movl 96(%rsp), %eax
    movl %eax, 60(%rsp)
    movl 104(%rsp), %eax
    movl %eax, 64(%rsp)
    cld
    mov $0x10, %eax
    mov %ax, %ds
    mov %ax, %es
    xor %eax, %eax
    mov %ax, %fs
    mov %ax, %gs
    mov %rsp, %rdi
.endm

.global linux64_int80
linux64_int80:
    SAVE_TRAP_FRAME
    call linux_syscall_from_regs
linux64_restore_frame:
    movl 48(%rsp), %eax
    mov %rax, 72(%rsp)
    movl 52(%rsp), %eax
    mov %rax, 80(%rsp)
    movl 56(%rsp), %eax
    mov %rax, 88(%rsp)
    movl 60(%rsp), %eax
    mov %rax, 96(%rsp)
    movl 64(%rsp), %eax
    mov %rax, 104(%rsp)
    movl 44(%rsp), %eax
    mov %ax, %ds
    movl 40(%rsp), %eax
    mov %ax, %es
    movl 36(%rsp), %eax
    mov %ax, %fs
    movl 32(%rsp), %eax
    mov %ax, %gs
    movl 0(%rsp), %edi
    movl 4(%rsp), %esi
    movl 8(%rsp), %ebp
    movl 16(%rsp), %ebx
    movl 20(%rsp), %edx
    movl 24(%rsp), %ecx
    movl 28(%rsp), %eax
    add $72, %rsp
    iretq

/* The timer while Linux programs run. Inside a system call (a wait that
 * enables interrupts) it only ticks, through the kernel's own stub: system
 * calls are never preempted. From ring 3 the process may be switched. */
.global linux64_timer
linux64_timer:
    testb $3, 8(%rsp)
    jnz 1f
    jmp *linux_timer_tick(%rip)
1:  SAVE_TRAP_FRAME
    call linux_task_timer
    jmp linux64_restore_frame

/* int linux_enter_user(unsigned int eip, unsigned int esp): ring 3, never
 * returns by itself; linux_leave_user(status) comes back here. */
.global linux_enter_user
linux_enter_user:
    pushfq
    cli
    push %rbp
    push %rbx
    push %r12
    push %r13
    push %r14
    push %r15
    mov %rsp, linux_saved_stack(%rip)
    mov $0x23, %eax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %fs
    mov %ax, %gs
    pushq $0x23
    mov %esi, %esi
    push %rsi
    pushq $0x202                /* IF=1: the timer may preempt the program; IOPL=0 */
    pushq $0x1b
    mov %edi, %edi
    push %rdi
    xor %eax, %eax
    xor %ebx, %ebx
    xor %ecx, %ecx
    xor %edx, %edx
    xor %esi, %esi
    xor %edi, %edi
    xor %ebp, %ebp
    iretq

.global linux_leave_user
linux_leave_user:
    mov $0x10, %eax
    mov %ax, %ds
    mov %ax, %es
    xor %eax, %eax
    mov %ax, %fs
    mov %ax, %gs
    mov linux_saved_stack(%rip), %rsp
    mov %edi, %eax
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbx
    pop %rbp
    popfq
    ret

.section .bss
.align 8
linux_saved_stack: .quad 0
.section .note.GNU-stack,"",@progbits
