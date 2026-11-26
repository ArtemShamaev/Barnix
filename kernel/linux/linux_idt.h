#ifndef BARNIX_LINUX_IDT_H
#define BARNIX_LINUX_IDT_H
void linux_idt_init(void);
void linux_idt_restore(void);
void linux_idt_resume(void);
#endif
