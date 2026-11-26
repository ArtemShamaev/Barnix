#ifndef BARNIX_LINUX_TTY_H
#define BARNIX_LINUX_TTY_H
/* The console as a Linux terminal (/dev/tty): termios modes, keys as the
 * bytes a VT sends, Ctrl+C as SIGINT to the foreground process group, and
 * the replies a terminal gives to queries (device attributes, cursor). */
void linux_tty_reset(int foreground);
/* Keys typed so far into the input queue (from the timer and idle loops). */
void linux_tty_pump(void);
/* Ctrl+C, which the keyboard driver takes out of the key stream. */
void linux_tty_control_c(void);
/* read(): bytes, 0 at end of input, -EAGAIN, LINUX_IO_BLOCK or LINUX_IO_INTERRUPT. */
int linux_tty_read(unsigned char *data, unsigned int count, int nonblocking);
int linux_tty_write(const unsigned char *data, unsigned int count);
/* poll(): bytes to read (canonical mode: a whole line or a key is waiting). */
int linux_tty_readable(void);
/* ioctl() on the terminal, or -ENOTTY (25). */
int linux_tty_ioctl(unsigned int request, unsigned int argument);
int linux_tty_foreground(void);   /* its process group */
#endif
