#ifndef RESTART_H
#define RESTART_H
/* After a KERNEL PANIC: wait for a key on the keyboard controller (the laptop's own keyboard)
 * and restart the machine through it; a USB-only keyboard cannot be read here, the power
 * button still works. Never returns. */
static inline unsigned char restart_inb(unsigned short port)
{ unsigned char v; __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(port)); return v; }
static inline void restart_outb(unsigned short port, unsigned char v)
{ __asm__ volatile("outb %0, %1" :: "a"(v), "Nd"(port)); }
static inline void restart_keyboard_pulse(void)
{
    for (unsigned int i = 0; i < 100000 && (restart_inb(0x64) & 2); i++) {}
    restart_outb(0x64, 0xfe);   /* pulse the reset line */
    for (;;) __asm__ volatile("cli; hlt");
}
static inline void panic_restart_on_key(void)
{
    __asm__ volatile("cli");
    while (restart_inb(0x64) & 1) restart_inb(0x60);   /* what was typed before the crash */
    for (;;) {
        unsigned char status = restart_inb(0x64);
        if (status & 1) {
            unsigned char code = restart_inb(0x60);
            if (!(status & 0x20) && !(code & 0x80)) break;   /* a key press, not the mouse or a release */
        }
        __asm__ volatile("pause");
    }
    restart_keyboard_pulse();
}
#endif
