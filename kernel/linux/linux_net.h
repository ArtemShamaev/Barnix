#ifndef BARNIX_LINUX_NET_H
#define BARNIX_LINUX_NET_H
/* Sockets of Linux programs (linux_net.c); index is a socket, results are
 * values or -errno, LINUX_IO_BLOCK to wait (the call runs again). */
int linux_net_init(void);
void linux_net_reset(void);
void linux_net_poll(void);
int linux_net_socket(unsigned int family, unsigned int type, unsigned int protocol);
void linux_net_close(int index);
int linux_net_connect(int index, unsigned int address, unsigned int length, int nonblocking);
int linux_net_bind(int index, unsigned int address, unsigned int length);
int linux_net_send(int index, const unsigned char *data, unsigned int count, int nonblocking,
                   unsigned int address, unsigned int length);
int linux_net_receive(int index, unsigned char *data, unsigned int count, int nonblocking, int peek,
                      unsigned int address, unsigned int length_address);
unsigned int linux_net_ready(int index);   /* poll bits: IN 1, OUT 4, ERR 8, HUP 16 */
int linux_net_shutdown(int index, unsigned int how);
int linux_net_name(int index, int peer, unsigned int address, unsigned int length_address);
int linux_net_option(int index, unsigned int level, unsigned int name, unsigned int value,
                     unsigned int length_address, int get);
#endif
