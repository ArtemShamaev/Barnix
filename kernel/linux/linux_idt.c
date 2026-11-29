#include <stdint.h>
#include "linux_idt.h"
#include "linux_abi.h"
#include "linux_exec.h"
#include "linux_task.h"
#include "linux_segments.h"
#include "barnix.h"
#include "irq.h"
#include "linux_memory.h"
#include "memory.h"

#ifndef __x86_64__
typedef struct { unsigned short low, selector; unsigned char zero, flags; unsigned short high; } __attribute__((packed)) IdtGate;
typedef struct { unsigned short limit; unsigned int address; } __attribute__((packed)) IdtPointer;
static IdtGate idt[256];
static IdtPointer previous_idt;
extern void linux_user_fault(void);
extern void linux_user_fault_error(void);
extern void linux_int80(void);
extern void linux_timer(void);
void (*linux_timer_tick)(void);   /* the kernel's stub, for ticks inside system calls */
extern void (*const linux_fault_stubs[32])(void);
extern unsigned int linux_fault_vector;

static void set_gate(unsigned int vector, void (*handler)(void), unsigned char flags)
{
    unsigned int address = (unsigned int)(uintptr_t)handler;
    idt[vector].low = address; idt[vector].selector = 0x08;
    idt[vector].zero = 0; idt[vector].flags = flags; /* present, DPL3, interrupt gate */
    idt[vector].high = address >> 16;
}
void linux_idt_init(void)
{
    for (unsigned int i = 0; i < 256; i++) { idt[i].low = 0; idt[i].selector = 0; idt[i].zero = 0; idt[i].flags = 0; idt[i].high = 0; }
    __asm__ volatile("sidtl %0" : "=m"(previous_idt));
    for (unsigned int i = 0; i < 32; i++) set_gate(i, linux_fault_stubs[i], 0x8E);
    set_gate(0x80, linux_int80, 0xEE);
    /* Timer and PIC gates (ring 0 only): an interrupt while IF=1 in the kernel side. */
    for (unsigned int i = 32; i < 256; i++) if (irq_gate_handler(i)) set_gate(i, irq_gate_handler(i), 0x8E);
    /* The timer may switch processes when it interrupts ring 3 (linux_task.c). */
    unsigned int timer = irq_timer_vector();
    if (timer) { linux_timer_tick = irq_gate_handler(timer); set_gate(timer, linux_timer, 0x8E); }
    IdtPointer pointer = {(unsigned short)(sizeof(idt) - 1), (unsigned int)(uintptr_t)idt};
    __asm__ volatile("lidtl %0" : : "m"(pointer));
}

#endif
unsigned int linux_io_deadline;
int linux_trace;   /* kernel command line "linux-trace": every system call on port 0xE9 */
static void trace_text(const char *text) { while (*text) __asm__ volatile("outb %0, %1" : : "a"(*text++), "Nd"((unsigned short)0xe9)); }
static void trace_number(int value)
{
    char digits[12]; int n = 0; unsigned int v = value < 0 ? (unsigned int)-value : (unsigned int)value;
    if (value < 0) trace_text("-");
    do { digits[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) { char c[2] = {digits[--n], 0}; trace_text(c); }
}
static void trace_hex(unsigned int value)
{
    char text[11] = "0x";
    for (int i = 0; i < 8; i++) text[2 + i] = "0123456789abcdef"[(value >> (28 - 4 * i)) & 15];
    text[10] = 0; trace_text(text);
}
/* Debugging (file /linux-count): system calls counted per process, printed
 * on port 0xE9 when the launch ends, without the cost of a full trace. */
int linux_count;
static unsigned int *counts;   /* [pid % 64][number % 512] */
void linux_count_prepare(void)   /* at a launch's start, before its pages take the memory */
{
    if (!counts) counts = memory_kernel_alloc(64 * 512 * 4);
    if (counts) memset(counts, 0, 64 * 512 * 4);
}
void linux_count_report(void)
{
    if (!linux_count || !counts) return;
    for (unsigned int p = 0; p < 64; p++) {
        unsigned int total = 0;
        for (unsigned int n = 0; n < 512; n++) total += counts[p * 512 + n];
        if (!total) continue;
        trace_text("[count pid%64 "); trace_number((int)p); trace_text(": "); trace_number((int)total);
        for (int top = 0; top < 6; top++) {
            unsigned int best = 0;
            for (unsigned int n = 1; n < 512; n++) if (counts[p * 512 + n] > counts[p * 512 + best]) best = n;
            if (!counts[p * 512 + best]) break;
            trace_text(" #"); trace_number((int)best); trace_text("x"); trace_number((int)counts[p * 512 + best]);
            counts[p * 512 + best] = 0;
        }
        trace_text("]\n");
    }
    memset(counts, 0, 64 * 512 * 4);
}
void linux_syscall_from_regs(LinuxTrapFrame *regs)
{
    if (linux_count && counts) counts[(unsigned int)linux_task_pid() % 64 * 512 + regs->eax % 512]++;
    if (linux_trace) {
        trace_text("["); trace_number(linux_task_pid()); trace_text("] @"); trace_number((int)irq_ticks());
        trace_text(" "); trace_number((int)regs->eax);
        trace_text("("); trace_hex(regs->ebx); trace_text(","); trace_hex(regs->ecx); trace_text(","); trace_hex(regs->edx); trace_text(")");
        /* the path of open, stat, access, readlink, execve and their *at forms */
        unsigned int n = regs->eax, path = n == 5 || n == 33 || n == 85 || n == 106 || n == 107 || n == 11 ||
                         n == 195 || n == 196 ? regs->ebx : n == 295 || n == 300 || n == 305 || n == 307 || n == 383 ? regs->ecx : 0;
        if (path && linux_user_range(path, 1)) {
            trace_text(" \"");
            for (unsigned int i = 0; i < 96 && linux_user_range(path + i, 1); i++) {
                char c[2] = {*(const char *)(uintptr_t)(path + i), 0};
                if (!c[0]) break;
                trace_text(c);
            }
            trace_text("\"");
        }
        trace_text("\n");
    }
    if (linux_task_syscall(regs)) {
        if (linux_trace) { trace_text("  -> "); trace_number((int)regs->eax); trace_text(" (pid "); trace_number(linux_task_pid()); trace_text(")\n"); }
        return;
    }
    LinuxSyscallFrame frame = {regs->eax, regs->ebx, regs->ecx, regs->edx,
                               regs->esi, regs->edi, regs->ebp};
    linux_io_deadline = 0;
    int result = linux_syscall_dispatch(&frame);
    if (result == LINUX_IO_INTERRUPT) { linux_signal_group(linux_task_pgid(), 2); result = -4; }   /* Ctrl+C in the line editor */
    if (result == LINUX_IO_WAIT || result == LINUX_IO_SIGPIPE) {
        linux_task_io_result(regs, result);
        return;
    }
    if (result == LINUX_IO_BLOCK) {
        linux_task_block(regs, linux_io_deadline);
        return;
    }
    regs->eax = (unsigned int)result;
    if (linux_trace) { trace_text("  -> "); trace_number(result); trace_text("\n"); }
    linux_exec_apply(regs);
    linux_task_return(regs);
}

#ifndef __x86_64__
void linux_idt_restore(void)
{
    __asm__ volatile("lidtl %0" : : "m"(previous_idt) : "memory");
}
/* Back to the Linux table after linux_idt_restore (a Barnix program ran). */
void linux_idt_resume(void)
{
    IdtPointer pointer = {(unsigned short)(sizeof(idt) - 1), (unsigned int)(uintptr_t)idt};
    __asm__ volatile("lidtl %0" : : "m"(pointer) : "memory");
}

/* A system call touched a user page that is made on first use. */
int linux_kernel_fault_resolve(const unsigned int *frame)
{
    unsigned int cr2;
    __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
    return linux_fault_vector == 14 && linux_memory_fault(cr2, frame[0] & 2);
}
/* A fault in the kernel while a Linux program runs: where it happened. */
void linux_kernel_fault(const unsigned int *frame)
{
    static char text[120];
    static const char hex[] = "0123456789abcdef";
    unsigned int cr2, values[4] = {linux_fault_vector, frame[1], frame[0], 0};
    __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
    values[3] = cr2;
    const char *names[4] = {" vector=", " eip=", " error=", " cr2="};
    const char *head = "Fault in Linux ABI kernel handler";
    int n = 0;
    while (*head) text[n++] = *head++;
    for (int i = 0; i < 4; i++) {
        for (const char *t = names[i]; *t; t++) text[n++] = *t;
        for (int shift = 28; shift >= 0; shift -= 4) text[n++] = hex[(values[i] >> shift) & 15];
    }
    text[n] = 0;
    for (int i = 0; i < n; i++) __asm__ volatile("outb %0, %1" : : "a"(text[i]), "Nd"((unsigned short)0xe9));
    panic(text);
}
#endif
