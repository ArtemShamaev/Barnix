.section .text
.global elf_enter
.type elf_enter, @function
elf_enter:
    push %ebp
    mov %esp, %ebp
    push %ebx
    push %esi
    push %edi
    pushfl
    mov %esp, saved_kernel_stack
    mov 8(%ebp), %eax
    mov 12(%ebp), %edx
    mov 16(%ebp), %ecx
    mov 20(%ebp), %ebx
    mov 24(%ebp), %esp
    and $-16, %esp
    sub $4, %esp
    push %ebx
    push %ecx
    push %edx
    call *%eax
elf_return:
    cld
    mov saved_kernel_stack, %esp
    lea 16(%esp), %ebp       /* above flags, edi, esi, ebx: elf_abort comes with any ebp */
    popfl
    pop %edi
    pop %esi
    pop %ebx
    leave
    ret
.size elf_enter, . - elf_enter

/* Ctrl+Alt+Backspace (irq_kernel_timer): the program's stack and the
 * interrupt frame on it are dropped; elf_enter returns status 130. */
.global elf_abort
.type elf_abort, @function
elf_abort:
    movl $130, %eax
    jmp elf_return
.size elf_abort, . - elf_abort
.section .bss
.align 4
.global saved_kernel_stack
saved_kernel_stack:
    .long 0
.section .note.GNU-stack,"",@progbits
