/* Application processors of the 64-bit kernel as compute workers: see
 * smp_ap64.S. They are woken once with the INIT/SIPI/SIPI broadcast, count
 * themselves in, and then wait for jobs. The boot processor runs its share of
 * a job through compat_call, because jobs are 32-bit program functions. */
#include "smp.h"
#include "memory.h"
#include "barnix.h"
#include "usb_time.h"
#include "irq.h"
#include "api32.h"
#include "cpu.h"
#include "linux_memory.h"

#define SMP_MAX 16
#define STACK_BYTES 16384U

typedef struct {
    unsigned int arrived, max, stack_bytes, stacks, entry;
    unsigned short gdt_limit;
    unsigned int gdt_base;
} __attribute__((packed)) TrampolineFields;

extern const unsigned char smp_trampoline[], smp_trampoline_end[];
extern char smp_tr_base[], smp_tr_gdt[], smp_tr_far[], smp_tr_protected[], smp_tr_gdt_offset[], smp_tr_fields[];
extern void smp_nmi(void);
extern void smp_ap_main(void);
extern const unsigned int smp_ap_stub_table[32];
extern void elf_abort(void);
volatile unsigned int smp64_fault_flag, smp64_fault_vector, smp64_fault_error, smp64_fault_eip;   /* smp_ap64.S */

static volatile unsigned int *lapic;
static int x2apic;
static TrampolineFields *fields;
/* Shared with smp_ap64.S (32-bit addresses; the job is a 32-bit function). ticket: the job generation
 * (high 16 bits) and the next index to claim, so a late core can never take an index of a newer job. */
volatile unsigned int smp64_started, smp64_generation, smp64_ticket, smp64_done, smp64_total, smp64_sleeping[SMP_MAX];
volatile unsigned int smp64_job, smp64_job_argument;
struct { unsigned short limit; unsigned int base; } __attribute__((packed)) smp64_ap_idtr;
static struct { unsigned short low, selector; unsigned char zero, flags; unsigned short high; } __attribute__((packed)) ap_idt[32];

static unsigned int atomic_add(volatile unsigned int *value, unsigned int add)
{
    __asm__ volatile("lock xaddl %0,%1" : "+r"(add), "+m"(*value) :: "memory");
    return add;
}
static int atomic_swap_if(volatile unsigned int *value, unsigned int old, unsigned int to)
{
    unsigned int seen;
    __asm__ volatile("lock cmpxchgl %2,%1" : "=a"(seen), "+m"(*value) : "r"(to), "0"(old) : "memory");
    return seen == old;
}
static void atomic_set(volatile unsigned int *value, unsigned int to)
{
    __asm__ volatile("xchgl %0,%1" : "+r"(to), "+m"(*value) :: "memory");
}
static void cpuid(unsigned int leaf, unsigned int *a, unsigned int *b, unsigned int *c, unsigned int *d)
{
    __asm__ volatile("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "a"(leaf), "c"(0));
}
static unsigned long long rdmsr(unsigned int msr)
{
    unsigned int lo, hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return lo | (unsigned long long)hi << 32;
}
static void wrmsr(unsigned int msr, unsigned long long value)
{
    __asm__ volatile("wrmsr" :: "c"(msr), "a"((unsigned int)value), "d"((unsigned int)(value >> 32)));
}

/* Interrupt command to every processor but this one. */
static void ipi_others(unsigned int command)
{
    command |= 3U << 18;
    if (x2apic) { wrmsr(0x830, command); return; }
    for (unsigned int limit = 1000000; (lapic[0x300 / 4] & (1U << 12)) && --limit;) __asm__ volatile("pause");
    lapic[0x310 / 4] = 0;
    lapic[0x300 / 4] = command;
    for (unsigned int limit = 1000000; (lapic[0x300 / 4] & (1U << 12)) && --limit;) __asm__ volatile("pause");
}

static void run_jobs(unsigned int tag)
{
    for (;;) {
        unsigned int claim = smp64_ticket, i = claim & 0xffff;
        if (claim >> 16 != tag || i >= smp64_total) return;
        if (!atomic_swap_if(&smp64_ticket, claim, claim + 1)) continue;
        compat_call(smp64_job, smp64_job_argument, i, 0);
        atomic_add(&smp64_done, 1);
    }
}

/* The highest free page below the EBDA for the real-mode entry. */
static unsigned int trampoline_page(void)
{
    unsigned int bytes = (unsigned int)(smp_trampoline_end - smp_trampoline);
    for (unsigned int page = 0x9e000; page >= 0x8000; page -= 4096)
        if (memory_low_free(page, bytes)) return page;
    return 0;
}

void smp_init(void)
{
    smp64_started = 0;
    unsigned int a, b, c, d;
    cpuid(0, &a, &b, &c, &d);
    if (a < 1) return;
    cpuid(1, &a, &b, &c, &d);
    if (!(d & (1U << 9)) || !(d & (1U << 5))) return;   /* local APIC, MSRs */
    unsigned long long base = rdmsr(0x1b);
    if (!(base & (1U << 11))) return;                    /* APIC disabled by firmware */
    x2apic = (base & (1U << 10)) != 0;
    if (!x2apic) {
        if (base >> 32) return;
        lapic = (volatile unsigned int *)(uintptr_t)(unsigned int)(base & 0xfffff000U);
        linux_memory_map_mmio((unsigned int)(uintptr_t)lapic, 4096);   /* the registers: uncached */
        lapic[0xf0 / 4] |= 0x1ff;                         /* software enable, spurious 0xff */
    } else wrmsr(0x80f, rdmsr(0x80f) | 0x1ff);
    unsigned int page = trampoline_page();
    void *stacks = memory_kernel_alloc(SMP_MAX * STACK_BYTES);
    if (!page || !stacks) return;

    /* The extra cores' exceptions: stop (vector 2, NMI, wakes a sleeping core). */
    for (unsigned int i = 0; i < 32; i++) {
        unsigned int handler = i == 2 ? (unsigned int)(uintptr_t)smp_nmi : smp_ap_stub_table[i];
        ap_idt[i].low = handler; ap_idt[i].selector = 0x38; ap_idt[i].zero = 0; ap_idt[i].flags = 0x8e; ap_idt[i].high = handler >> 16;
    }
    smp64_ap_idtr.limit = sizeof(ap_idt) - 1; smp64_ap_idtr.base = (unsigned int)(uintptr_t)ap_idt;

    unsigned char *code = (unsigned char *)(uintptr_t)page;
    memcpy(code, smp_trampoline, (unsigned int)(smp_trampoline_end - smp_trampoline));
    *(unsigned int *)(code + (unsigned int)(uintptr_t)smp_tr_base) = page;
    *(unsigned int *)(code + (unsigned int)(uintptr_t)smp_tr_gdt) = page + (unsigned int)(uintptr_t)smp_tr_gdt_offset;
    *(unsigned int *)(code + (unsigned int)(uintptr_t)smp_tr_far) = page + (unsigned int)(uintptr_t)smp_tr_protected;
    fields = (TrampolineFields *)(code + (unsigned int)(uintptr_t)smp_tr_fields);
    fields->arrived = 0; fields->max = SMP_MAX - 1; fields->stack_bytes = STACK_BYTES;
    fields->stacks = (unsigned int)(uintptr_t)stacks; fields->entry = (unsigned int)(uintptr_t)smp_ap_main;
    struct { unsigned short limit; unsigned long long base; } __attribute__((packed)) gdtr;
    __asm__ volatile("sgdt %0" : "=m"(gdtr));
    fields->gdt_limit = gdtr.limit; fields->gdt_base = (unsigned int)gdtr.base;

    ipi_others(0x4500);                   /* INIT, level assert */
    usb_delay_ms(10);
    for (int i = 0; i < 2; i++) {         /* START-UP at page >> 12 */
        ipi_others(0x4600 | page >> 12);
        usb_delay_ms(1);
    }
    /* Wait until the cores that answered have left the trampoline. */
    for (int ms = 0; ms < 100; ms++) {
        usb_delay_ms(1);
        unsigned int arrived = fields->arrived > SMP_MAX - 1 ? SMP_MAX - 1 : fields->arrived;
        if (ms >= 20 && arrived && smp64_started == arrived) break;
    }
}

int smp_lapic(volatile unsigned int **mmio)
{
    if (mmio) *mmio = lapic;
    return x2apic ? 2 : lapic ? 1 : 0;
}
unsigned int smp_cpus(void) { return smp64_started + 1; }
int smp_on_extra_core(unsigned int esp) { (void)esp; return 0; }

static volatile int parallel_busy;
int smp_parallel_busy(void) { return parallel_busy; }

/* An extra core faulted inside a job: say so and stop the program, like a crash on the boot processor.
 * The core itself stays halted; the others finish later jobs. */
static void ap_crash(void)
{
    char text[128] = "\nProgram crashed on an extra processor core: ";
    unsigned int n = (unsigned int)strlen(text);
    const char *name = cpu_exception_name(smp64_fault_vector);
    while (*name && n < sizeof(text) - 40) text[n++] = *name++;
    const char *at = ", EIP 0x";
    while (*at) text[n++] = *at++;
    for (int shift = 28; shift >= 0; shift -= 4) text[n++] = "0123456789abcdef"[(smp64_fault_eip >> shift) & 15];
    text[n++] = '\n'; text[n] = 0;
    print(RED, text);
    smp64_fault_flag = 0;
    parallel_busy = 0;
    elf_abort();
}

/* job and argument are 32-bit addresses of the running program. */
void smp_parallel32(unsigned int fn, unsigned int argument, unsigned int count)
{
    if (!fn || !count) return;
    parallel_busy = 1;
    if (!smp64_started || count == 1 || count > 0x8000) {
        for (unsigned int i = 0; i < count; i++) compat_call(fn, argument, i, 0);
        parallel_busy = 0;
        return;
    }
    unsigned int tag = (smp64_generation + 1) & 0xffff;
    smp64_job = fn; smp64_job_argument = argument; smp64_total = count;
    atomic_set(&smp64_done, 0);
    atomic_set(&smp64_ticket, tag << 16);
    atomic_add(&smp64_generation, 1);
    int wake = 0;
    for (unsigned int i = 0; i < SMP_MAX; i++) if (smp64_sleeping[i]) wake = 1;
    if (wake) ipi_others(0x0400);         /* NMI */
    run_jobs(tag);
    unsigned int wait_start = irq_ticks();
    while (smp64_done < count) {
        if (smp64_fault_flag) ap_crash();
        if (irq_timer_active() && irq_ticks() - wait_start > 15000)
            panic("SMP worker stalled: parallel rendering did not finish in 15 seconds");
        __asm__ volatile("pause");
    }
    parallel_busy = 0;
}

/* The kernel's table entry (programs get api32_parallel instead): 64-bit job pointers run here, in order. */
void smp_parallel(void (*job)(void *argument, unsigned int index), void *argument, unsigned int count)
{
    for (unsigned int i = 0; i < count; i++) job(argument, i);
}
