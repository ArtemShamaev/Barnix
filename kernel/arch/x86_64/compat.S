/* Barnix programs on the 64-bit kernel (stage 3). A program is 32-bit code
 * built for the i386 ABI. It runs in ring 0 in a 32-bit compatibility code
 * segment (GDT 0x38), on the identity map, with the same arena as before,
 * and reaches the kernel through a table of 32-bit thunks: each thunk
 * switches to 64-bit code, loads the cdecl arguments from the program's
 * stack into the SysV registers, calls the kernel function and returns to
 * the program in compatibility mode. */
#define SEL_CODE64 0x08
#define SEL_CODE32 0x38
#define THUNKS 96

.section .text
.code64

/* unsigned int compat_call(entry, a, b, c): calls the 32-bit function
 * entry(a, b, c) in compatibility mode on the current stack (below 4 GiB). */
.global compat_call
compat_call:
    push %rbx
    push %rbp
    push %r12
    push %r13
    push %r14
    push %r15
    mov %rsp, %rbp              /* the program keeps ebp, so it comes back */
    and $-16, %rsp
    sub $16, %rsp
    mov %esi, (%rsp)
    mov %edx, 4(%rsp)
    mov %ecx, 8(%rsp)
    mov %edi, compat_entry(%rip)
    pushq $SEL_CODE32
    lea compat_enter32(%rip), %rax
    push %rax
    lretq
compat_return64:
    cld
    mov %rbp, %rsp
    mov %eax, %eax
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbp
    pop %rbx
    ret

/* int elf_enter(entry, api, argc, argv, stack_top): the program's main. */
.global elf_enter
elf_enter:
    push %rbx
    push %rbp
    push %r12
    push %r13
    push %r14
    push %r15
    pushfq
    mov %rsp, saved_kernel_stack(%rip)
    mov %r8, %rsp
    and $-16, %rsp
    mov %edx, %edx
    mov %ecx, %ecx
    call compat_call
elf_return:
    cld
    mov saved_kernel_stack(%rip), %rsp
    popfq
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbp
    pop %rbx
    ret
/* Ctrl+Alt+Backspace: the program's stack is dropped, elf_enter returns 130. */
.global elf_abort
elf_abort:
    mov $130, %eax
    jmp elf_return

/* The 64-bit half of a thunk, entered by a far jump from thunk_common32 on
 * the program's stack: [esp] = thunk index, [esp+4] = return address,
 * [esp+8...] = the cdecl arguments. */
thunk_common64:
    mov %esp, %esp              /* the upper half of rsp is not defined after the far jump */
    cld
    mov %rsi, %r12              /* esi, edi, ebx belong to the program; the SysV callee may spoil rsi/rdi */
    mov %rdi, %r13
    mov %rbx, %r14
    mov %rsp, %rbx
    mov (%rbx), %eax
    lea thunk_targets(%rip), %r15
    mov (%r15,%rax,8), %r15
    mov 8(%rbx), %edi
    mov 12(%rbx), %esi
    mov 16(%rbx), %edx
    mov 20(%rbx), %ecx
    mov 24(%rbx), %r8d
    mov 28(%rbx), %r9d
    mov 32(%rbx), %r10d
    mov 36(%rbx), %r11d
    and $-16, %rsp
    sub $16, %rsp
    mov %r10, (%rsp)
    mov %r11, 8(%rsp)
    xor %eax, %eax
    call *%r15
    mov %rbx, %rsp
    mov %r14, %rbx
    mov %r12, %rsi
    mov %r13, %rdi
    ljmpl *thunk_back(%rip)

.section .rodata
.align 8
thunk_back:
    .long thunk_back32
    .word SEL_CODE32

.section .bss
.align 8
.global saved_kernel_stack, thunk_targets
saved_kernel_stack: .quad 0
thunk_targets: .skip 8 * THUNKS
compat_entry: .long 0

/* 32-bit code: below 4 GiB with the rest of the kernel image. */
.section .text
.code32
compat_enter32:
    mov compat_entry, %eax
    call *%eax
    ljmp $SEL_CODE64, $compat_return64
thunk_back32:
    add $4, %esp
    ret
thunk_common32:
    ljmp $SEL_CODE64, $thunk_common64

.balign 16
.global thunk_table
thunk_table:
.set tn, 0
.rept THUNKS
    push $tn
    jmp thunk_common32
    .balign 8
    .set tn, tn + 1
.endr
.section .note.GNU-stack,"",@progbits
