/* System timer interrupt for the x86_64 kernel (the API of kernel/irq.h).
 * Stage 2 uses the 8254 PIT at 1000 Hz on the legacy PIC; the Local APIC
 * timer comes with SMP. The handler only counts ticks, so it is safe at any
 * point. */
#include <stdint.h>
#include "irq.h"
#include "cpu.h"
#include "smp.h"
#include "timer.h"
#include "linux_memory.h"

#define VECTOR_PIC 0x20
#define VECTOR_TIMER 0x30
#define VECTOR_SPURIOUS 0xff
#define HZ 1000

extern void (*const irq_pic_stubs[16])(void);
extern void irq_lapic_timer(void);
extern void irq_spurious_stub(void);
extern volatile unsigned int irq_tick_count;
extern volatile unsigned int *irq_lapic_eoi;   /* xAPIC EOI register; 0 for x2APIC */
static int lapic_mode;
static volatile unsigned int *lapic;
static int x2apic;

int elf_stopped;
static int active;

static void out8(unsigned short port, unsigned char value) { __asm__ volatile("outb %0,%1" :: "a"(value), "Nd"(port) : "memory"); }
static void io_wait(void) { out8(0x80, 0); }

void irq_pic_init(void)
{
    out8(0x20, 0x11); io_wait(); out8(0xa0, 0x11); io_wait();
    out8(0x21, VECTOR_PIC); io_wait(); out8(0xa1, VECTOR_PIC + 8); io_wait();
    out8(0x21, 4); io_wait(); out8(0xa1, 2); io_wait();
    out8(0x21, 1); io_wait(); out8(0xa1, 1); io_wait();
    out8(0x21, 0xff); out8(0xa1, 0xff);
}

static void wrmsr(unsigned int msr, unsigned int value) { __asm__ volatile("wrmsr" :: "c"(msr), "a"(value), "d"(0)); }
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
static unsigned int apic_read(unsigned int offset) { return x2apic ? rdmsr_low(0x800 + (offset >> 4)) : lapic[offset >> 2]; }

/* LAPIC timer at 1000 Hz. Its clock is measured against the TSC (calibrated by timer.c without the
 * PIT, which newer Intel boards gate off): count down from the maximum during 10 ms of TSC delay. */
static int lapic_timer_start(void)
{
    if (!timer_tsc_per_ms()) return 0;
    volatile unsigned int *mmio;
    int kind = smp_lapic(&mmio);
    if (!kind) return 0;
    x2apic = kind == 2; lapic = mmio;
    if (!x2apic && linux_memory_map_mmio((unsigned int)(uintptr_t)mmio, 4096)) return 0;
    irq_lapic_eoi = x2apic ? 0 : (volatile unsigned int *)(uintptr_t)((unsigned int)(uintptr_t)mmio + 0xb0);
    cpu_set_gate(VECTOR_TIMER, irq_lapic_timer, 0);
    cpu_set_gate(VECTOR_SPURIOUS, irq_spurious_stub, 0);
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
static unsigned int measure(unsigned int ms)
{
    unsigned int start = irq_tick_count;
    timer_delay_ms(ms);
    return irq_tick_count - start;
}

void irq_init(void)
{
    irq_pic_init();
    for (unsigned int i = 0; i < 16; i++) cpu_set_gate(VECTOR_PIC + i, irq_pic_stubs[i], 0);
    unsigned int ticks = 0;
    const char *mode = "none";
    if (lapic_timer_start()) {
        lapic_mode = 1; mode = "lapic";
        __asm__ volatile("sti" ::: "memory");
        ticks = measure(100);
        if (!ticks) { __asm__ volatile("cli" ::: "memory"); lapic_timer_stop(); lapic_mode = 0; }
    }
    if (!ticks) {
        mode = "pit";
        unsigned int count = 1193182U / HZ;
        out8(0x43, 0x34);                                 /* channel 0, rate generator */
        out8(0x40, count & 255); out8(0x40, count >> 8);
        out8(0x21, 0xfe);                                 /* unmask IRQ0 only */
        __asm__ volatile("sti" ::: "memory");
        ticks = measure(100);
        if (!ticks) { __asm__ volatile("cli" ::: "memory"); out8(0x21, 0xff); mode = "none"; }
    }
    active = ticks != 0;
    const char *text = "timer: ";
    for (; *text; text++) out8(0xe9, (unsigned char)*text);
    for (text = mode; *text; text++) out8(0xe9, (unsigned char)*text);
    out8(0xe9, '\n');
}

int irq_timer_active(void) { return active; }
unsigned int irq_timer_vector(void) { return !active ? 0 : lapic_mode ? VECTOR_TIMER : VECTOR_PIC; }
void irq_timer_ack(void)
{
    irq_tick_count++;
    if (!lapic_mode) out8(0x20, 0x20);
    else if (x2apic) wrmsr(0x80b, 0);
    else *irq_lapic_eoi = 0;
}
unsigned int irq_ticks(void) { return irq_tick_count; }

void irq_idle(void)
{
    if (!active) { __asm__ volatile("pause"); return; }
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; sti; hlt; testl $0x200, %k0; jnz 1f; cli; 1:" : "=r"(flags) :: "memory", "cc");
}

void (*irq_gate_handler(unsigned int vector))(void)
{
    if (vector >= VECTOR_PIC && vector < VECTOR_PIC + 16) return irq_pic_stubs[vector - VECTOR_PIC];
    if (vector == VECTOR_TIMER) return irq_lapic_timer;
    if (vector == VECTOR_SPURIOUS) return irq_spurious_stub;
    return 0;
}
