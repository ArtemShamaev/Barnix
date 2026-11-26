/* System timer interrupt: see irq.h. */
#include <stdint.h>
#include "irq.h"
#include "smp.h"
#include "timer.h"
#include "linux_memory.h"
#include "fault.h"
#include "keyboard.h"
#include "app_abi.h"
#include "audio.h"

#define VECTOR_PIC 0x20
#define VECTOR_TIMER 0x30
#define VECTOR_SPURIOUS 0xff
#define HZ 1000

extern void (*const irq_pic_stubs[16])(void);
extern void irq_lapic_timer(void);
extern void irq_spurious_stub(void);
extern void irq_kernel_timer(void);
extern volatile unsigned int irq_tick_count;
extern volatile unsigned int *irq_lapic_eoi;   /* xAPIC EOI register; 0 for x2APIC */

static int active;
static const char *mode_name = "none";
static volatile unsigned int *lapic;
static int x2apic;

static void out8(unsigned short port, unsigned char value) { __asm__ volatile("outb %0,%1" :: "a"(value), "Nd"(port) : "memory"); }
static void io_wait(void) { out8(0x80, 0); }
static void wrmsr(unsigned int msr, unsigned int value)
{
    __asm__ volatile("wrmsr" :: "c"(msr), "a"(value), "d"(0));
}
static unsigned int rdmsr_low(unsigned int msr)
{
    unsigned int lo, hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return lo;
}

/* Local APIC register by xAPIC MMIO offset (x2APIC: MSR 0x800 + offset / 16). */
static void apic_write(unsigned int offset, unsigned int value)
{
    if (x2apic) wrmsr(0x800 + (offset >> 4), value); else lapic[offset >> 2] = value;
}
static unsigned int apic_read(unsigned int offset)
{
    return x2apic ? rdmsr_low(0x800 + (offset >> 4)) : lapic[offset >> 2];
}

/* Legacy PICs to vectors 0x20-0x2F with every line masked: the BIOS leaves
 * them at 0x08-0x0F, on top of CPU exceptions. */
void irq_pic_init(void)
{
    out8(0x20, 0x11); io_wait(); out8(0xa0, 0x11); io_wait();
    out8(0x21, VECTOR_PIC); io_wait(); out8(0xa1, VECTOR_PIC + 8); io_wait();
    out8(0x21, 4); io_wait(); out8(0xa1, 2); io_wait();
    out8(0x21, 1); io_wait(); out8(0xa1, 1); io_wait();
    out8(0x21, 0xff); out8(0xa1, 0xff);
}

/* LAPIC timer at 1000 Hz. Its clock is measured against the TSC (already
 * calibrated by timer.c without the PIT): count down from the maximum during
 * 10 ms of TSC delay. Returns 0 when it does not count. */
static int lapic_timer_start(void)
{
    if (!timer_tsc_per_ms()) return 0;
    volatile unsigned int *mmio;
    int kind = smp_lapic(&mmio);
    if (!kind) return 0;
    x2apic = kind == 2; lapic = mmio;
    if (!x2apic && linux_memory_map_mmio((unsigned int)(uintptr_t)mmio, 4096)) return 0;   /* Linux paging */
    irq_lapic_eoi = x2apic ? 0 : (volatile unsigned int *)(uintptr_t)((unsigned int)(uintptr_t)mmio + 0xb0);
    apic_write(0x80, 0);                                  /* task priority: accept every vector */
    apic_write(0x3e0, 3);                                 /* divide by 16 */
    apic_write(0x320, 0x10000 | VECTOR_TIMER);            /* one-shot, masked */
    apic_write(0x380, 0xffffffffU);
    timer_delay_ms(10);
    unsigned int left = apic_read(0x390), per_ms = (0xffffffffU - left) / 10;
    apic_write(0x380, 0);
    if (left == 0xffffffffU || per_ms < 16) return 0;
    apic_write(0x320, 1U << 17 | VECTOR_TIMER);           /* periodic */
    apic_write(0x380, per_ms);
    return 1;
}
static void lapic_timer_stop(void)
{
    apic_write(0x320, 0x10000 | VECTOR_TIMER);
    apic_write(0x380, 0);
}

static void pit_timer_start(void)
{
    unsigned int count = 1193182U / HZ;
    out8(0x43, 0x34);                                     /* channel 0, rate generator */
    out8(0x40, count & 255); out8(0x40, count >> 8);
    out8(0x21, 0xfe);                                     /* unmask IRQ0 only */
}
static void pit_timer_stop(void) { out8(0x21, 0xff); }

static void debug_text(const char *text) { for (; *text; text++) out8(0xe9, (unsigned char)*text); }
static void debug_number(unsigned int value)
{
    char digits[11]; int n = 0;
    do digits[n++] = (char)('0' + value % 10); while ((value /= 10) && n < 10);
    while (n) out8(0xe9, (unsigned char)digits[--n]);
}

/* 100 ms of TSC delay with interrupts on: how many ticks arrived. */
static unsigned int measure(void)
{
    unsigned int start = irq_tick_count;
    timer_delay_ms(100);
    return irq_tick_count - start;
}

void irq_init(void)
{
    irq_pic_init();
    unsigned int ticks = 0;
    if (lapic_timer_start()) {
        mode_name = "lapic";
        __asm__ volatile("sti" ::: "memory");
        ticks = measure();
        if (!ticks) { __asm__ volatile("cli" ::: "memory"); lapic_timer_stop(); }
    }
    if (!ticks) {
        mode_name = "pit";
        pit_timer_start();
        __asm__ volatile("sti" ::: "memory");
        ticks = measure();
        if (!ticks) { __asm__ volatile("cli" ::: "memory"); pit_timer_stop(); mode_name = "none"; }
    }
    active = ticks != 0;
    if (active) fault_set_gate(irq_timer_vector(), irq_kernel_timer);
    debug_text("timer: ");
    debug_text(mode_name);
    if (active) { debug_text(" 1000 Hz, 100 ms = "); debug_number(ticks); debug_text(" ticks"); }
    debug_text("\n");
}

int irq_timer_active(void) { return active; }

/* Every 20 ms, while the code of a native program (ring 0, in its arena) was
 * interrupted, not the kernel's: Ctrl+Alt+Backspace stops it. Kernel code
 * (a system call of the program, a driver) is never cut off, and neither is
 * smp_parallel with jobs on the other cores. regs: pusha, then eip, cs. */
int elf_stopped;
int irq_timer_kernel(const unsigned int *regs)
{
    static unsigned int keys_checked, audio_checked;
    irq_timer_ack();
    if (active && irq_tick_count - audio_checked >= 10) {
        audio_checked = irq_tick_count;
        audio_update();
    }
    unsigned int eip = regs[8], cs = regs[9];
    if (irq_tick_count - keys_checked < 20 || cs != 0x08 ||
        eip < APP_LOAD_MIN || eip >= APP_STACK_TOP || smp_parallel_busy()) return 0;
    keys_checked = irq_tick_count;
    if (keyboard_interrupt(0) != 2 && !keyboard_take_stop()) return 0;
    elf_stopped = 1;
    return 1;
}
unsigned int irq_timer_vector(void)
{
    return !active ? 0 : mode_name[0] == 'l' ? VECTOR_TIMER : VECTOR_PIC;
}
void irq_timer_ack(void)
{
    irq_tick_count++;
    if (mode_name[0] == 'p') out8(0x20, 0x20);
    else if (x2apic) wrmsr(0x80b, 0);
    else *irq_lapic_eoi = 0;
}
unsigned int irq_ticks(void) { return irq_tick_count; }

void irq_idle(void)
{
    if (!active) { __asm__ volatile("pause"); return; }
    unsigned int flags;
    __asm__ volatile("pushfl; popl %0; sti; hlt; testl $0x200, %0; jnz 1f; cli; 1:" : "=r"(flags) :: "memory", "cc");
}

void (*irq_gate_handler(unsigned int vector))(void)
{
    if (vector >= VECTOR_PIC && vector < VECTOR_PIC + 16) return irq_pic_stubs[vector - VECTOR_PIC];
    if (vector == VECTOR_TIMER) return irq_lapic_timer;
    if (vector == VECTOR_SPURIOUS) return irq_spurious_stub;
    return 0;
}
