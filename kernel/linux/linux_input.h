#ifndef BARNIX_LINUX_INPUT_H
#define BARNIX_LINUX_INPUT_H
/* /dev/input/event0 (keyboard) and event1 (mouse) for Linux programs
 * (linux_input.c): evdev events, ioctls and poll. */
void linux_input_reset(void);
void linux_input_pump(void);           /* the timer and idle loops: new keys and motion */
int linux_input_keyboard_open(void);   /* keys go to event0, not to the terminal */
int linux_input_open(unsigned int device);
void linux_input_close(unsigned int device);
int linux_input_read(unsigned int device, unsigned char *data, unsigned int count, int nonblocking);
unsigned int linux_input_ready(unsigned int device);
int linux_input_ioctl(unsigned int device, unsigned int request, unsigned int argument);
#endif
