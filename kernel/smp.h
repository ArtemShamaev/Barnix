#ifndef SMP_H
#define SMP_H
/* Extra processor cores for native programs. The kernel itself stays on the
 * boot processor; the others only run smp_parallel jobs, with paging off and
 * interrupts disabled, and sleep in hlt until an NMI wakes them. */
void smp_init(void);
/* Processors that take part in smp_parallel, the boot processor included. */
unsigned int smp_cpus(void);
/* Whether a stack address belongs to an extra core (fault reports). */
int smp_on_extra_core(unsigned int esp);
/* Calls job(argument, i) once for every i in 0..count-1 on all processors
 * and returns when every call has finished. Jobs must not use the Barnix API. */
void smp_parallel(void (*job)(void *argument, unsigned int index), void *argument, unsigned int count);
/* 1 while smp_parallel runs: a program must not be stopped then. */
int smp_parallel_busy(void);
/* The boot processor's Local APIC as smp_init found it: 0 none, 1 xAPIC (MMIO
 * base in *mmio), 2 x2APIC (MSRs). */
int smp_lapic(volatile unsigned int **mmio);
#endif
