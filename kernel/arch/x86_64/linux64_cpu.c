/* The processor side of Linux i386 programs on the 64-bit kernel: the system
 * call and timer gates, the ring-0 stack for ring 3, and the exceptions of
 * programs, which arrive through cpu_exception and are given to the Linux
 * task code as i386 trap frames. */
#include <stdint.h>
#include "cpu.h"
#include "linux_idt.h"
#include "linux_tss.h"
#include "linux_abi.h"
#include "linux_task.h"
#include "linux_memory.h"
#include "irq.h"

extern void linux64_int80(void);
extern void linux64_timer(void);
void (*linux_timer_tick)(void);   /* the kernel's stub, for ticks inside system calls */
unsigned int linux_fault_vector, linux_fault_error;
static int gates_installed;

/* A system call must never overwrite the suspended caller's kernel stack. */
static unsigned char syscall_stack[32768] __attribute__((aligned(16)));

void linux_tss_init(void)
{
    cpu_set_kernel_stack((uint64_t)(uintptr_t)(syscall_stack + sizeof(syscall_stack)));
}

static void frame_from_cpu(const CpuFrame *f, LinuxTrapFrame *t)
{
    unsigned int ds, es, fs, gs;
    __asm__ volatile("mov %%ds, %0; mov %%es, %1; mov %%fs, %2; mov %%gs, %3" : "=r"(ds), "=r"(es), "=r"(fs), "=r"(gs));
    *t = (LinuxTrapFrame){(unsigned int)f->rdi, (unsigned int)f->rsi, (unsigned int)f->rbp, 0, (unsigned int)f->rbx,
                          (unsigned int)f->rdx, (unsigned int)f->rcx, (unsigned int)f->rax, gs, fs, es, ds,
                          (unsigned int)f->rip, (unsigned int)f->cs, (unsigned int)f->rflags, (unsigned int)f->rsp, (unsigned int)f->ss};
}
static void frame_to_cpu(const LinuxTrapFrame *t, CpuFrame *f)
{
    f->rdi = t->edi; f->rsi = t->esi; f->rbp = t->ebp; f->rbx = t->ebx; f->rdx = t->edx; f->rcx = t->ecx; f->rax = t->eax;
    f->rip = t->eip; f->cs = t->cs; f->rflags = t->eflags; f->rsp = t->user_esp; f->ss = t->ss;
    unsigned int ds = t->ds, es = t->es, fs = t->fs, gs = t->gs;
    __asm__ volatile("mov %0, %%ds; mov %1, %%es; mov %2, %%fs; mov %3, %%gs" : : "r"((uint16_t)ds), "r"((uint16_t)es), "r"((uint16_t)fs), "r"((uint16_t)gs));
}

/* Exceptions while a Linux program runs: of the program itself (SIGSEGV, or a page made on first touch),
 * or of a system call touching a user page that does not exist yet. */
static int linux_fault(CpuFrame *f)
{
    if (!gates_installed) return 0;
    linux_fault_vector = (unsigned int)f->vector;
    linux_fault_error = (unsigned int)f->error;
    if (f->cs & 3) {
        LinuxTrapFrame t;
        frame_from_cpu(f, &t);
        linux_task_fault_from_regs(&t);
        frame_to_cpu(&t, f);
        return 1;
    }
    if (f->vector == 14) {
        uint64_t cr2;
        __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
        return cr2 < 0x100000000ULL && linux_memory_fault((unsigned int)cr2, (int)(f->error & 2));
    }
    return 0;
}

void linux_idt_init(void)
{
    unsigned int timer = irq_timer_vector();
    cpu_set_gate(0x80, linux64_int80, 3);
    if (timer) { linux_timer_tick = irq_gate_handler(timer); cpu_set_gate(timer, linux64_timer, 0); }
    cpu_fault_hook = linux_fault;
    gates_installed = 1;
}
/* The kernel's own timer gate while a Barnix program runs. */
void linux_idt_restore(void)
{
    unsigned int timer = irq_timer_vector();
    if (timer) cpu_set_gate(timer, irq_gate_handler(timer), 0);
    gates_installed = 0;
}
void linux_idt_resume(void)
{
    unsigned int timer = irq_timer_vector();
    if (timer) cpu_set_gate(timer, linux64_timer, 0);
    gates_installed = 1;
}
