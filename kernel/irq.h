#ifndef IRQ_H
#define IRQ_H
/* System timer interrupt (1000 Hz) on the boot processor, used to idle the CPU.
 * Primary source is the Local APIC timer (calibrated against the TSC, because
 * the 8254 is clock-gated on newer Intel boards); PIT channel 0 on the PIC is
 * the fallback. With neither, interrupts stay off and waits keep polling.
 * The handler only counts ticks, so it is safe at any point. */
/* The legacy PICs moved off the exception vectors, every line masked: a
 * stray BIOS timer tick never looks like a CPU fault (early Linux programs
 * of the self-test kernel run with interrupts on). Called first at boot. */
void irq_pic_init(void);
/* Remap and mask the PICs, start the timer, self-check it (100 ms, logged to
 * port 0xE9) and, when it works, enable interrupts (sti) on this processor.
 * Call after fault_init() and smp_init(). */
void irq_init(void);
/* 1 when the timer interrupt runs (tick counter advances), else 0. */
int irq_timer_active(void);
/* Ticks since irq_init, one per millisecond; wraps after 49 days (compare by
 * subtraction). */
unsigned int irq_ticks(void);
/* Halt until the next interrupt, then return with the caller's IF unchanged
 * (sti;hlt closes the lost-wakeup window). Without a timer: a plain pause. */
void irq_idle(void);
/* The vector the running timer uses (0 without one) and its acknowledgement
 * for a handler of its own (the Linux one): counts the tick, sends the EOI. */
unsigned int irq_timer_vector(void);
/* Set when Ctrl+Alt+Backspace stopped a native program (elf.c reports it). */
extern int elf_stopped;
void irq_timer_ack(void);
/* Gate target for a vector the timer/PIC code owns (0x20-0x2F, 0x30, 0xFF), else 0. */
void (*irq_gate_handler(unsigned int vector))(void);
#endif
