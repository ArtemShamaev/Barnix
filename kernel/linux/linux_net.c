/* Sockets of Linux programs over Barnix's network stack (drivers/net):
 * TCP clients (connect, send, recv, shutdown, poll) and UDP (bind,
 * connect, sendto, recvfrom; glibc's DNS resolver). IPv4 only: AF_INET6,
 * AF_UNIX and AF_NETLINK fail with EAFNOSUPPORT and programs fall back.
 * The stack is polled: the timer and the idle loop call linux_net_poll. */
#include "linux_net.h"
#include "linux_task.h"
#include "linux_abi.h"
#include "barnix.h"
#include "memory.h"
#include "net.h"
#include <stdint.h>

enum { SOCKETS = 48, DATAGRAMS = 4, DATAGRAM = 1472 };
enum { EAGAIN = 11, EBADF = 9, EFAULT = 14, EINVAL = 22, EAFNOSUPPORT = 97, EISCONN = 106, ENOTCONN = 107,
       ECONNREFUSED = 111, ETIMEDOUT = 110, ENETUNREACH = 101, EINPROGRESS = 115, EALREADY = 114,
       EPIPE = 32, ECONNRESET = 104, EOPNOTSUPP = 95, EMSGSIZE = 90, EDESTADDRREQ = 89, ENOBUFS = 105,
       ENOPROTOOPT = 92 };
typedef struct { unsigned int source, port, length; unsigned char data[DATAGRAM]; } Datagram;
typedef struct {
    int used, udp, handle, connecting, connected, error, shut_write;
    unsigned int local_port, remote, remote_port;
    unsigned int head, count;
    Datagram queue[DATAGRAMS];
} Socket;
static Socket *sockets;
static int any_open;

static unsigned int be16(const unsigned char *p) { return (unsigned int)p[0] << 8 | p[1]; }
static unsigned int be32(const unsigned char *p) { return (unsigned int)p[0] << 24 | (unsigned int)p[1] << 16 | (unsigned int)p[2] << 8 | p[3]; }
static void put_be16(unsigned char *p, unsigned int v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }
static void put_be32(unsigned char *p, unsigned int v) { p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v; }
static int errno_of(int problem)
{
    return problem == BARNIX_NET_REFUSED ? -ECONNREFUSED : problem == BARNIX_NET_TIMEOUT ? -ETIMEDOUT :
           problem == BARNIX_NET_BUSY ? -ENOBUFS : -ENETUNREACH;
}
static unsigned int free_port(void)
{
    for (;;) {
        unsigned int random;
        net_random(&random, sizeof(random));
        unsigned int port = 49152 + (random & 0x3fff), taken = 0;
        for (int i = 0; i < SOCKETS; i++) if (sockets[i].used && sockets[i].local_port == port) taken = 1;
        if (!taken) return port;
    }
}
static void udp_input(unsigned int source, unsigned int source_port, unsigned int port,
                      const unsigned char *data, unsigned int length)
{
    if (!sockets) return;
    for (int i = 0; i < SOCKETS; i++) {
        Socket *s = &sockets[i];
        if (!s->used || !s->udp || s->local_port != port) continue;
        if (s->connected && (s->remote != source || s->remote_port != source_port)) continue;
        if (s->count == DATAGRAMS || length > DATAGRAM) return;   /* dropped, as a full Linux queue would */
        Datagram *d = &s->queue[(s->head + s->count++) % DATAGRAMS];
        d->source = source; d->port = source_port; d->length = length;
        memcpy(d->data, data, (int)length);
        linux_io_event();
        return;
    }
}
int linux_net_init(void)
{
    if (sockets) return 0;
    sockets = memory_kernel_alloc(SOCKETS * sizeof(Socket));
    if (!sockets) return -12;
    memset(sockets, 0, SOCKETS * sizeof(Socket));
    net_udp_hook = udp_input;
    return 0;
}
/* A launch starts with no sockets; the previous one's connections go. */
void linux_net_reset(void)
{
    if (!sockets) return;
    for (int i = 0; i < SOCKETS; i++) if (sockets[i].used) linux_net_close(i);
    any_open = 0;
}
void linux_net_poll(void)
{
    if (!any_open) return;
    net_poll();
    linux_io_event();
}

int linux_net_socket(unsigned int family, unsigned int type, unsigned int protocol)
{
    if (linux_net_init()) return -ENOBUFS;
    if (family != 2) return -EAFNOSUPPORT;
    type &= 0xf;
    if (type != 1 && type != 2) return -EINVAL;   /* SOCK_STREAM, SOCK_DGRAM */
    if (protocol && protocol != (type == 1 ? 6U : 17U)) return -93;   /* EPROTONOSUPPORT */
    for (int i = 0; i < SOCKETS; i++) {
        Socket *s = &sockets[i];
        if (s->used) continue;
        memset(s, 0, sizeof(*s) - sizeof(s->queue));
        s->used = 1; s->udp = type == 2; s->handle = -1;
        if (s->udp) s->local_port = free_port();
        any_open = 1;
        return i;
    }
    return -24;   /* EMFILE */
}
void linux_net_close(int index)
{
    Socket *s = &sockets[index];
    if (!s->used) return;
    if (s->handle >= 0) net_close(s->handle);
    s->used = 0; s->handle = -1;
    any_open = 0;
    for (int i = 0; i < SOCKETS; i++) if (sockets[i].used) any_open = 1;
}
static int read_address(unsigned int address, unsigned int length, unsigned int *ip, unsigned int *port)
{
    if (length < 8 || !linux_user_range(address, 8)) return -EFAULT;
    const unsigned char *a = (const unsigned char *)(uintptr_t)address;
    unsigned int family = a[0] | a[1] << 8;
    if (family != 2) return family == 0 ? -EINVAL : -EAFNOSUPPORT;
    *port = be16(a + 2); *ip = be32(a + 4);
    return 0;
}
static int write_address(unsigned int address, unsigned int length_address, unsigned int ip, unsigned int port)
{
    if (!address) return 0;
    if (!linux_user_range(length_address, 4)) return -EFAULT;
    unsigned int room;
    memcpy(&room, (const void *)(uintptr_t)length_address, 4);
    unsigned char a[16];
    memset(a, 0, sizeof(a));
    a[0] = 2; put_be16(a + 2, port); put_be32(a + 4, ip);
    unsigned int n = room < 16 ? room : 16;
    if (n && !linux_user_range(address, n)) return -EFAULT;
    memcpy((void *)(uintptr_t)address, a, (int)n);
    unsigned int full = 16;
    memcpy((void *)(uintptr_t)length_address, &full, 4);
    return 0;
}
static int connection_state(Socket *s)
{
    int error = 0, flags = net_status(s->handle, &error);
    if (s->connecting && !(flags & 8)) {
        s->connecting = 0;
        if (flags & 4) { s->error = errno_of(error ? error : BARNIX_NET_REFUSED); net_close(s->handle); s->handle = -1; }
        else s->connected = 1;
    }
    return flags;
}
int linux_net_connect(int index, unsigned int address, unsigned int length, int nonblocking)
{
    Socket *s = &sockets[index];
    unsigned int ip, port;
    int error = read_address(address, length, &ip, &port);
    if (error == -EINVAL && s->udp) { s->connected = 0; return 0; }   /* AF_UNSPEC: dissolve */
    if (error) return error;
    if (s->udp) { s->remote = ip; s->remote_port = port; s->connected = 1; return 0; }
    if (s->connected) return -EISCONN;
    if (s->connecting) {   /* again, or the same call after waiting */
        net_poll();
        connection_state(s);
        if (s->connected) return 0;
        if (s->error) { int e = s->error; s->error = 0; return e; }
        if (nonblocking) return -EALREADY;
        linux_io_deadline = 0;
        return LINUX_IO_BLOCK;
    }
    char text[16]; unsigned int n = 0;
    for (int shift = 24; shift >= 0; shift -= 8) {
        unsigned int v = ip >> shift & 255;
        if (v >= 100) text[n++] = (char)('0' + v / 100);
        if (v >= 10) text[n++] = (char)('0' + v / 10 % 10);
        text[n++] = (char)('0' + v % 10);
        if (shift) text[n++] = '.';
    }
    text[n] = 0;
    int handle = net_open(text, port | 0x10000);   /* asynchronous */
    if (handle < 0) return errno_of(handle);
    s->handle = handle; s->remote = ip; s->remote_port = port; s->connecting = 1;
    unsigned int remote;
    net_ends(handle, &s->local_port, &remote, &port);
    if (nonblocking) return -EINPROGRESS;
    linux_io_deadline = 0;
    return LINUX_IO_BLOCK;
}
int linux_net_bind(int index, unsigned int address, unsigned int length)
{
    Socket *s = &sockets[index];
    unsigned int ip, port;
    int error = read_address(address, length, &ip, &port);
    if (error) return error;
    if (!s->udp) return port ? -EOPNOTSUPP : 0;   /* no listening TCP yet */
    if (port) {
        for (int i = 0; i < SOCKETS; i++)
            if (i != index && sockets[i].used && sockets[i].udp && sockets[i].local_port == port) return -98;   /* EADDRINUSE */
        s->local_port = port;
    }
    return 0;
}
int linux_net_send(int index, const unsigned char *data, unsigned int count, int nonblocking,
                   unsigned int address, unsigned int length)
{
    Socket *s = &sockets[index];
    if (s->udp) {
        unsigned int ip = s->remote, port = s->remote_port;
        if (address) { int error = read_address(address, length, &ip, &port); if (error) return error; }
        else if (!s->connected) return -EDESTADDRREQ;
        if (count > DATAGRAM) return -EMSGSIZE;
        int problem = net_udp_send(ip, s->local_port, port, data, count);
        return problem ? (problem < -1 ? errno_of(problem) : -ENETUNREACH) : (int)count;
    }
    if (s->connecting) connection_state(s);
    if (s->error) { int e = s->error; s->error = 0; return e; }
    if (!s->connected) return s->connecting ? -EAGAIN : -ENOTCONN;
    if (s->shut_write) return -EPIPE;
    int sent = net_send_some(s->handle, data, count);
    if (sent < 0) return -EPIPE;
    if (sent > 0) return sent;
    net_poll();
    if (nonblocking) return -EAGAIN;
    linux_io_deadline = 0;
    return LINUX_IO_BLOCK;
}
int linux_net_receive(int index, unsigned char *data, unsigned int count, int nonblocking, int peek,
                      unsigned int address, unsigned int length_address)
{
    Socket *s = &sockets[index];
    net_poll();
    if (s->udp) {
        if (!s->count) {
            if (nonblocking) return -EAGAIN;
            linux_io_deadline = 0;
            return LINUX_IO_BLOCK;
        }
        Datagram *d = &s->queue[s->head];
        unsigned int n = d->length < count ? d->length : count;
        memcpy(data, d->data, (int)n);
        int error = write_address(address, length_address, d->source, d->port);
        if (error) return error;
        if (!peek) { s->head = (s->head + 1) % DATAGRAMS; s->count--; }
        return (int)n;
    }
    if (s->connecting) connection_state(s);
    if (s->error) { int e = s->error; s->error = 0; return e; }
    if (!s->connected) return s->connecting ? -EAGAIN : -ENOTCONN;
    if (!count) return 0;
    int got = net_recv(s->handle, data, count, 0);
    if (got >= 0) {
        if (address) write_address(address, length_address, s->remote, s->remote_port);
        return got;   /* 0: the peer closed */
    }
    if (got == -1) return -ECONNRESET;
    if (nonblocking) return -EAGAIN;
    linux_io_deadline = 0;
    return LINUX_IO_BLOCK;
}
unsigned int linux_net_ready(int index)
{
    Socket *s = &sockets[index];
    if (s->udp) return (s->count ? 1U : 0U) | 4U;
    if (!s->connecting && !s->connected) return s->error ? 13U : 16U;   /* nothing to wait for: HUP */
    unsigned int flags = (unsigned int)connection_state(s);
    if (s->connecting) return 0;
    if (s->error) return 13U;   /* IN, OUT and ERR: the failed connect is reported */
    unsigned int ready = 0;
    if (flags & 1) ready |= 1;
    if ((flags & 2) && !s->shut_write) ready |= 4;
    if (flags & 4) ready |= 17;   /* readable end, HUP */
    return ready;
}
int linux_net_shutdown(int index, unsigned int how)
{
    Socket *s = &sockets[index];
    if (how > 2) return -EINVAL;
    if (s->udp) return s->connected ? 0 : -ENOTCONN;
    if (!s->connected) return -ENOTCONN;
    if (how >= 1) { net_shutdown(s->handle); s->shut_write = 1; }
    return 0;
}
int linux_net_name(int index, int peer, unsigned int address, unsigned int length_address)
{
    Socket *s = &sockets[index];
    if (peer) {
        if (!s->connected) return -ENOTCONN;
        return write_address(address, length_address, s->remote, s->remote_port);
    }
    BarnixNetInfo info;
    unsigned int ip = !net_info(&info) ? info.address : 0;
    return write_address(address, length_address, s->connected || s->connecting || s->udp ? ip : 0, s->local_port);
}
int linux_net_option(int index, unsigned int level, unsigned int name, unsigned int value, unsigned int length_address, int get)
{
    Socket *s = &sockets[index];
    if (!get) return 0;   /* TCP_NODELAY, SO_KEEPALIVE, SO_REUSEADDR, timeouts: accepted */
    if (!linux_user_range(length_address, 4)) return -EFAULT;
    unsigned int room;
    memcpy(&room, (const void *)(uintptr_t)length_address, 4);
    if (room < 4 || !linux_user_range(value, 4)) return -EINVAL;
    int answer = 0;
    if (level == 1 && name == 4) {   /* SO_ERROR: a finished connect's outcome */
        if (s->connecting) connection_state(s);
        answer = -s->error; s->error = 0;
    } else if (level == 1 && name == 3) answer = s->udp ? 2 : 1;   /* SO_TYPE */
    else if (level == 1 && (name == 7 || name == 8)) answer = 262144;   /* SO_SNDBUF, SO_RCVBUF */
    else if (level == 1 && name == 39) answer = 2;   /* SO_DOMAIN */
    else if (level == 1 && name == 38) answer = s->udp ? 17 : 6;   /* SO_PROTOCOL */
    else if (level == 6 && name == 2) answer = 1460;   /* TCP_MAXSEG */
    else if (level != 1 && level != 6 && level != 0 && level != 17) return -ENOPROTOOPT;
    memcpy((void *)(uintptr_t)value, &answer, 4);
    room = 4;
    memcpy((void *)(uintptr_t)length_address, &room, 4);
    return 0;
}
