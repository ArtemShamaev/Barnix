/* Application processors of the 64-bit kernel. They are only compute workers
 * for smp_parallel jobs, which are 32-bit program code: so they stay in 32-bit
 * protected mode with paging off, as on the 32-bit kernel, on the identity
 * addresses the programs use. kernel/smp_entry.S (the real-mode trampoline,
 * smp_idle, smp_nmi) is shared; this is the loop it calls. */
#define SPIN_BEFORE_SLEEP 200000
    .text
    .code32
    .global smp_ap_main
smp_ap_main:                     /* [esp+4] = the core's index */
    mov 4(%esp), %ebx
    ljmp $0x38, $1f              /* the kernel GDT's 32-bit code segment: iret from smp_nmi needs it */
1:  mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    lidt smp64_ap_idtr
    /* INIT leaves CR0.CD/NW set: caches on, x87 and SSE enabled as on the boot processor. */
    mov %cr0, %eax
    and $~0x6000000c, %eax       /* CD, NW, EM, TS */
    or $2, %eax                  /* MP */
    mov %eax, %cr0
    wbinvd
    mov %cr4, %eax
    or $0x600, %eax              /* OSFXSR, OSXMMEXCPT */
    mov %eax, %cr4
    fninit
    lock incl smp64_started
    mov smp64_generation, %esi   /* esi: the generation seen */
    xor %edi, %edi               /* edi: spins */
ap_loop:
    mov smp64_generation, %eax
    cmp %esi, %eax
    je ap_wait
    mov %eax, %esi
    call ap_run_jobs
    xor %edi, %edi
    jmp ap_loop
ap_wait:
    inc %edi
    cmp $SPIN_BEFORE_SLEEP, %edi
    jae ap_sleep
    pause
    jmp ap_loop
ap_sleep:
    movl $1, %eax
    xchg %eax, smp64_sleeping(,%ebx,4)
    push %esi
    push $smp64_generation
    call smp_idle
    add $8, %esp
    movl $0, %eax
    xchg %eax, smp64_sleeping(,%ebx,4)
    xor %edi, %edi
    jmp ap_loop

/* Claims job indices of the current generation (esi) until none is left. */
ap_run_jobs:
    movzwl %si, %ebp             /* the tag: the low 16 bits of the generation */
1:  mov smp64_ticket, %eax
    mov %eax, %ecx
    shr $16, %ecx
    cmp %ebp, %ecx
    jne 2f
    movzwl %ax, %edx             /* the index */
    cmp smp64_total, %edx
    jae 2f
    lea 1(%eax), %ecx
    lock cmpxchg %ecx, smp64_ticket
    jne 1b
    push %edx
    push smp64_job_argument
    call *smp64_job
    add $8, %esp
    lock incl smp64_done
    jmp 1b
2:  ret

/* An exception on an extra core: note what happened for the boot processor (smp_parallel32 reports it and
 * stops the program), then stop this core for good. One stub per vector tells which one it was. */
    .irp n,0,1,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
smp_ap_stub_\n:
    movl $\n, smp64_fault_vector
    jmp smp_ap_fault_common
    .endr
smp_ap_fault_common:
    cli
    mov smp64_fault_vector, %eax
    mov $((1<<8)|(1<<10)|(1<<11)|(1<<12)|(1<<13)|(1<<14)|(1<<17)|(1<<21)|(1<<30)), %edx   /* vectors with an error code */
    bt %eax, %edx
    jc 1f
    mov (%esp), %ecx             /* eip */
    xor %edx, %edx
    jmp 2f
1:  mov (%esp), %edx             /* error code, then eip */
    mov 4(%esp), %ecx
2:  mov %edx, smp64_fault_error
    mov %ecx, smp64_fault_eip
    movl $1, smp64_fault_flag
3:  hlt
    jmp 3b

    .section .rodata
    .align 4
    .global smp_ap_stub_table
smp_ap_stub_table:
    .long smp_ap_stub_0, smp_ap_stub_1, 0, smp_ap_stub_3, smp_ap_stub_4, smp_ap_stub_5, smp_ap_stub_6, smp_ap_stub_7
    .long smp_ap_stub_8, smp_ap_stub_9, smp_ap_stub_10, smp_ap_stub_11, smp_ap_stub_12, smp_ap_stub_13, smp_ap_stub_14, smp_ap_stub_15
    .long smp_ap_stub_16, smp_ap_stub_17, smp_ap_stub_18, smp_ap_stub_19, smp_ap_stub_20, smp_ap_stub_21, smp_ap_stub_22, smp_ap_stub_23
    .long smp_ap_stub_24, smp_ap_stub_25, smp_ap_stub_26, smp_ap_stub_27, smp_ap_stub_28, smp_ap_stub_29, smp_ap_stub_30, smp_ap_stub_31
    .text
    .section .note.GNU-stack,"",@progbits
