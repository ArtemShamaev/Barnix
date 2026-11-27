#ifndef BARNIX_LINUX_UNIX_H
#define BARNIX_LINUX_UNIX_H
/* Local sockets (AF_UNIX) of Linux programs (linux_unix.c); index is a
 * socket, results are values or -errno, LINUX_IO_BLOCK to wait. */
int linux_unix_init(void);
void linux_unix_reset(void);
int linux_unix_socket(unsigned int type);
int linux_unix_pair(unsigned int type, int *ends);
void linux_unix_close(int index);
int linux_unix_bind(int index, unsigned int address, unsigned int length);
int linux_unix_listen(int index, unsigned int backlog);
int linux_unix_connect(int index, unsigned int address, unsigned int length, int nonblocking);
int linux_unix_accept(int index, int nonblocking, unsigned int address, unsigned int length_address);
int linux_unix_send(int index, const unsigned char *data, unsigned int count, int nonblocking,
                    unsigned int address, unsigned int length);
int linux_unix_receive(int index, unsigned char *data, unsigned int count, int nonblocking, int peek,
                       unsigned int address, unsigned int length_address);
unsigned int linux_unix_ready(int index);   /* poll bits: IN 1, OUT 4, ERR 8, HUP 16 */
int linux_unix_shutdown(int index, unsigned int how);
int linux_unix_name(int index, int peer, unsigned int address, unsigned int length_address);
int linux_unix_option(int index, unsigned int level, unsigned int name, unsigned int value,
                      unsigned int length_address, int get);
/* Whether a socket is bound to path; release frees the name (unlink). */
int linux_unix_bound(const char *path, int release);
#endif
