/* Local sockets (AF_UNIX) of Linux programs: what the X server and its
 * clients, D-Bus and many programs talk through. Stream, datagram and
 * seqpacket sockets, names in the file system's namespace (kept by the
 * kernel, not on disk) or abstract ("\0name"), socketpair, listen and
 * accept, SO_PEERCRED. Each socket receives into its own ring buffer; a
 * datagram or seqpacket record is [length][bytes] in it. No descriptor
 * passing (SCM_RIGHTS) yet. */
#include "linux_unix.h"
#include "linux_task.h"
#include "linux_abi.h"
#include "barnix.h"
#include "memory.h"
#include "permissions.h"
#include <stdint.h>

enum { ENDPOINTS = 48, BUFFER = 65536, BACKLOG = 16, NAME = 108 };
enum { EAGAIN = 11, EFAULT = 14, EINVAL = 22, ENOENT = 2, EPIPE = 32, EADDRINUSE = 98, ECONNREFUSED = 111,
       ENOTCONN = 107, EISCONN = 106, EOPNOTSUPP = 95, EMSGSIZE = 90, EDESTADDRREQ = 89, ENOBUFS = 105,
       ENOPROTOOPT = 92, ESOCKTNOSUPPORT = 94, ECONNRESET = 104 };
enum { STREAM = 1, DGRAM = 2, SEQPACKET = 5 };
typedef struct {
    int used, type, listening, connected, peer;   /* peer: index of the other end, -1 none */
    int peer_gone, shut_read, shut_write, read_closed;   /* read_closed: the peer will write no more */
    int owner;   /* the name is its own (bind), not a copy an accepted socket shows */
    unsigned int name_length;   /* bytes of sun_path (abstract ones start with 0) */
    unsigned char name[NAME];
    int pending[BACKLOG];
    unsigned int pending_count, backlog;
    unsigned char *ring;
    unsigned int head, count;
    int pid, uid;
} Endpoint;
static Endpoint *endpoints;
static unsigned char *rings;

int linux_unix_init(void)
{
    if (endpoints) return 0;
    endpoints = memory_kernel_alloc(ENDPOINTS * sizeof(Endpoint));
    rings = memory_kernel_alloc(ENDPOINTS * BUFFER);
    return endpoints && rings ? 0 : -12;
}
void linux_unix_reset(void)
{
    if (endpoints) memset(endpoints, 0, ENDPOINTS * sizeof(Endpoint));
}

static int take(int type)
{
    if (!endpoints) return -ENOBUFS;
    for (int i = 0; i < ENDPOINTS; i++) {
        Endpoint *e = &endpoints[i];
        if (e->used) continue;
        memset(e, 0, sizeof(*e));
        e->used = 1; e->type = type; e->peer = -1;
        e->ring = rings + (unsigned int)i * BUFFER;
        e->pid = linux_task_pid(); e->uid = permissions_uid();
        return i;
    }
    return -ENOBUFS;
}
int linux_unix_socket(unsigned int type)
{
    type &= 0xf;   /* SOCK_NONBLOCK and SOCK_CLOEXEC are the caller's */
    if (type != STREAM && type != DGRAM && type != SEQPACKET) return -ESOCKTNOSUPPORT;
    return take((int)type);
}
int linux_unix_pair(unsigned int type, int *ends)
{
    int a = linux_unix_socket(type);
    if (a < 0) return a;
    int b = take(endpoints[a].type);
    if (b < 0) { endpoints[a].used = 0; return b; }
    endpoints[a].peer = b; endpoints[b].peer = a;
    endpoints[a].connected = endpoints[b].connected = 1;
    ends[0] = a; ends[1] = b;
    return 0;
}
static void lose_peer(int index)
{
    Endpoint *e = &endpoints[index];
    e->peer_gone = 1; e->read_closed = 1;
}
void linux_unix_close(int index)
{
    Endpoint *e = &endpoints[index];
    if (!e->used) return;
    if (e->peer >= 0 && endpoints[e->peer].used && endpoints[e->peer].peer == index) {
        lose_peer(e->peer);
        endpoints[e->peer].peer = -1;
    }
    /* Connections nobody accepted end with the listener. */
    for (unsigned int i = 0; i < e->pending_count; i++) {
        int server = e->pending[i];
        int client = endpoints[server].peer;
        if (client >= 0) { lose_peer(client); endpoints[client].peer = -1; }
        endpoints[server].used = 0;
    }
    e->used = 0;
    linux_io_event();
}

/* sockaddr_un at address: family 1, then the path; the name in out. */
static int read_name(unsigned int address, unsigned int length, unsigned char *out, unsigned int *size)
{
    if (length < 2 || length > 2 + NAME || !linux_user_range(address, length)) return -EINVAL;
    const unsigned char *a = (const unsigned char *)(uintptr_t)address;
    if ((a[0] | a[1] << 8) != 1) return -EINVAL;   /* AF_UNIX */
    unsigned int n = length - 2;
    if (n && a[2]) {   /* a path: up to its zero */
        unsigned int k = 0;
        while (k < n && a[2 + k]) k++;
        n = k;
    }
    memcpy(out, a + 2, n);
    *size = n;
    return 0;
}
static int write_name(const Endpoint *e, unsigned int address, unsigned int length_address)
{
    if (!address || !length_address) return 0;
    if (!linux_user_range(length_address, 4)) return -EFAULT;
    unsigned int room, full = 2 + e->name_length + (e->name_length && e->name[0] ? 1 : 0);
    memcpy(&room, (const void *)(uintptr_t)length_address, 4);
    unsigned char bytes[2 + NAME + 1];
    memset(bytes, 0, sizeof(bytes));
    bytes[0] = 1;
    memcpy(bytes + 2, e->name, e->name_length);
    unsigned int n = room < full ? room : full;
    if (n && !linux_user_range(address, n)) return -EFAULT;
    memcpy((void *)(uintptr_t)address, bytes, n);
    memcpy((void *)(uintptr_t)length_address, &full, 4);
    return 0;
}
static int find_name(const unsigned char *name, unsigned int length, int listening_only)
{
    for (int i = 0; i < ENDPOINTS; i++) {
        Endpoint *e = &endpoints[i];
        if (e->used && e->owner && e->name_length == length && length && !memcmp(e->name, name, length) &&
            (!listening_only || e->listening || e->type == DGRAM)) return i;
    }
    return -1;
}
int linux_unix_bind(int index, unsigned int address, unsigned int length)
{
    Endpoint *e = &endpoints[index];
    if (e->name_length) return -EINVAL;
    unsigned char name[NAME];
    unsigned int size;
    int error = read_name(address, length, name, &size);
    if (error) return error;
    if (!size) {   /* autobind: an abstract name of five hex digits */
        static unsigned int next = 0x10000;
        name[0] = 0;
        for (int d = 0; d < 5; d++) name[1 + d] = "0123456789abcdef"[(next >> (16 - 4 * d)) & 15];
        size = 6; next++;
    }
    if (find_name(name, size, 0) >= 0) return -EADDRINUSE;
    memcpy(e->name, name, size); e->name_length = size; e->owner = 1;
    return 0;
}
int linux_unix_listen(int index, unsigned int backlog)
{
    Endpoint *e = &endpoints[index];
    if (e->type == DGRAM) return -EOPNOTSUPP;
    if (e->connected) return -EINVAL;
    if (!e->name_length) {   /* listening unbound: autobind */
        e->name[0] = 0; e->name[1] = 'L'; e->name[2] = (unsigned char)('a' + index % 26);
        e->name_length = 3; e->owner = 1;
    }
    e->listening = 1;
    e->backlog = backlog < 1 ? 1 : backlog > BACKLOG ? BACKLOG : backlog;
    return 0;
}
int linux_unix_connect(int index, unsigned int address, unsigned int length, int nonblocking)
{
    Endpoint *e = &endpoints[index];
    unsigned char name[NAME];
    unsigned int size;
    int error = read_name(address, length, name, &size);
    if (error) return error;
    int target = find_name(name, size, 1);
    if (target < 0) return size && name[0] ? -ENOENT : -ECONNREFUSED;
    Endpoint *t = &endpoints[target];
    if (e->type == DGRAM) {   /* the default destination */
        if (t->type != DGRAM) return -ECONNREFUSED;
        e->peer = target; e->connected = 1;
        return 0;
    }
    if (e->connected) return -EISCONN;
    if (e->listening || t->type != e->type) return -ECONNREFUSED;
    if (t->pending_count == t->backlog) {
        if (nonblocking) return -EAGAIN;
        linux_io_deadline = 0;
        return LINUX_IO_BLOCK;
    }
    int server = take(e->type);
    if (server < 0) return server;
    Endpoint *s = &endpoints[server];
    memcpy(s->name, t->name, t->name_length); s->name_length = t->name_length;
    s->pid = t->pid; s->uid = t->uid;
    s->peer = index; s->connected = 1;
    e->peer = server; e->connected = 1;
    t->pending[t->pending_count++] = server;
    linux_io_event();
    return 0;
}
int linux_unix_accept(int index, int nonblocking, unsigned int address, unsigned int length_address)
{
    Endpoint *e = &endpoints[index];
    if (!e->listening) return -EINVAL;
    if (!e->pending_count) {
        if (nonblocking) return -EAGAIN;
        linux_io_deadline = 0;
        return LINUX_IO_BLOCK;
    }
    int server = e->pending[0];
    for (unsigned int i = 1; i < e->pending_count; i++) e->pending[i - 1] = e->pending[i];
    e->pending_count--;
    int client = endpoints[server].peer;
    if (client >= 0) {   /* the peer's name, as getpeername gives it: usually none */
        int error = write_name(&endpoints[client], address, length_address);
        if (error) { linux_unix_close(server); return error; }
    }
    linux_io_event();
    return server;
}

/* Room in a ring and the copies in and out of it. */
static unsigned int room(const Endpoint *e) { return BUFFER - e->count; }
static void ring_put(Endpoint *e, const unsigned char *data, unsigned int n)
{
    unsigned int at = (e->head + e->count) % BUFFER, first = BUFFER - at < n ? BUFFER - at : n;
    memcpy(e->ring + at, data, first);
    memcpy(e->ring, data + first, n - first);
    e->count += n;
}
static void ring_get(Endpoint *e, unsigned char *data, unsigned int n, unsigned int skip, int consume)
{
    unsigned int at = (e->head + skip) % BUFFER, first = BUFFER - at < n ? BUFFER - at : n;
    if (data) { memcpy(data, e->ring + at, first); memcpy(data + first, e->ring, n - first); }
    if (consume) { e->head = (e->head + skip + n) % BUFFER; e->count -= skip + n; }
}
int linux_unix_send(int index, const unsigned char *data, unsigned int count, int nonblocking,
                    unsigned int address, unsigned int length)
{
    Endpoint *e = &endpoints[index];
    if (e->shut_write) return -EPIPE;
    int target = e->peer;
    if (e->type == DGRAM && address) {
        unsigned char name[NAME];
        unsigned int size;
        int error = read_name(address, length, name, &size);
        if (error) return error;
        target = find_name(name, size, 1);
        if (target < 0) return size && name[0] ? -ENOENT : -ECONNREFUSED;
    }
    if (target < 0 || !endpoints[target].used) {
        if (e->type == DGRAM) return e->connected ? -ECONNREFUSED : -EDESTADDRREQ;
        return e->peer_gone ? -EPIPE : -ENOTCONN;
    }
    Endpoint *t = &endpoints[target];
    if (t->shut_read && e->type != DGRAM) return -EPIPE;
    if (e->type == STREAM) {
        if (!count) return 0;
        unsigned int n = room(t) < count ? room(t) : count;
        if (!n) {
            if (nonblocking) return -EAGAIN;
            linux_io_deadline = 0;
            return LINUX_IO_BLOCK;
        }
        ring_put(t, data, n);
        linux_io_event();
        return (int)n;
    }
    if (count + 4 > BUFFER) return -EMSGSIZE;
    if (room(t) < count + 4) {
        if (nonblocking) return -EAGAIN;
        linux_io_deadline = 0;
        return LINUX_IO_BLOCK;
    }
    ring_put(t, (const unsigned char *)&count, 4);
    ring_put(t, data, count);
    linux_io_event();
    return (int)count;
}
int linux_unix_receive(int index, unsigned char *data, unsigned int count, int nonblocking, int peek,
                       unsigned int address, unsigned int length_address)
{
    Endpoint *e = &endpoints[index];
    if (e->listening) return -EINVAL;
    if (!e->count) {
        if (e->shut_read || e->read_closed) return 0;
        if (e->type != DGRAM && !e->connected) return -ENOTCONN;
        if (nonblocking) return -EAGAIN;
        linux_io_deadline = 0;
        return LINUX_IO_BLOCK;
    }
    if (address && length_address && linux_user_range(length_address, 4)) {   /* no sender name */
        unsigned int two = 2;
        if (linux_user_range(address, 2)) { unsigned short family = 1; memcpy((void *)(uintptr_t)address, &family, 2); }
        memcpy((void *)(uintptr_t)length_address, &two, 4);
    }
    if (e->type == STREAM) {
        unsigned int n = e->count < count ? e->count : count;
        ring_get(e, data, n, 0, !peek);
        if (!peek) linux_io_event();
        return (int)n;
    }
    unsigned int size;
    ring_get(e, (unsigned char *)&size, 4, 0, 0);
    unsigned int n = size < count ? size : count;
    ring_get(e, data, n, 4, 0);
    if (!peek) { ring_get(e, 0, size, 4, 1); linux_io_event(); }
    return (int)n;   /* a longer record is cut, as Linux does without MSG_TRUNC */
}
unsigned int linux_unix_ready(int index)
{
    Endpoint *e = &endpoints[index];
    unsigned int bits = 0;
    if (e->listening) return e->pending_count ? 1U : 0U;
    if (e->count || e->read_closed || e->shut_read) bits |= 1;
    int target = e->peer;
    if (target >= 0 && endpoints[target].used && !e->shut_write && room(&endpoints[target]) > 4) bits |= 4;
    if (e->type == DGRAM && target < 0) bits |= 4;
    if (e->peer_gone) bits |= 16 | 4;   /* writing gives EPIPE now, not a wait */
    return bits;
}
int linux_unix_shutdown(int index, unsigned int how)
{
    Endpoint *e = &endpoints[index];
    if (how > 2) return -EINVAL;
    if (e->type != DGRAM && !e->connected) return -ENOTCONN;
    if (how != 1) e->shut_read = 1;
    if (how != 0) {
        e->shut_write = 1;
        if (e->peer >= 0 && endpoints[e->peer].used) endpoints[e->peer].read_closed = 1;
    }
    linux_io_event();
    return 0;
}
int linux_unix_name(int index, int peer, unsigned int address, unsigned int length_address)
{
    Endpoint *e = &endpoints[index];
    if (peer) {
        if (e->peer < 0 || !endpoints[e->peer].used) return -ENOTCONN;
        return write_name(&endpoints[e->peer], address, length_address);
    }
    return write_name(e, address, length_address);
}
int linux_unix_option(int index, unsigned int level, unsigned int name, unsigned int value,
                      unsigned int length_address, int get)
{
    Endpoint *e = &endpoints[index];
    if (!get) return level == 1 || level == 0 ? 0 : -ENOPROTOOPT;   /* SO_PASSCRED, buffer sizes: accepted */
    if (level != 1) return -ENOPROTOOPT;
    unsigned int words[3], size = 4;
    if (name == 17) {   /* SO_PEERCRED: pid, uid, gid of the peer */
        const Endpoint *p = e->peer >= 0 && endpoints[e->peer].used ? &endpoints[e->peer] : e;
        words[0] = (unsigned int)p->pid; words[1] = words[2] = (unsigned int)p->uid; size = 12;
    } else if (name == 3) words[0] = (unsigned int)e->type;            /* SO_TYPE */
    else if (name == 4) words[0] = 0;                                   /* SO_ERROR */
    else if (name == 7 || name == 8) words[0] = BUFFER;                 /* SO_SNDBUF, SO_RCVBUF */
    else if (name == 30) words[0] = (unsigned int)e->listening;         /* SO_ACCEPTCONN */
    else if (name == 39) words[0] = 1;                                  /* SO_DOMAIN: AF_UNIX */
    else if (name == 16) words[0] = 0;                                  /* SO_PASSCRED */
    else return -ENOPROTOOPT;
    if (!linux_user_range(length_address, 4)) return -EFAULT;
    unsigned int given;
    memcpy(&given, (const void *)(uintptr_t)length_address, 4);
    if (given < size) size = given;
    if (size && !linux_user_range(value, size)) return -EFAULT;
    memcpy((void *)(uintptr_t)value, words, size);
    memcpy((void *)(uintptr_t)length_address, &size, 4);
    return 0;
}
/* A path a socket is bound to (stat shows a socket there, unlink frees it). */
int linux_unix_bound(const char *path, int release)
{
    if (!endpoints) return 0;
    unsigned int n = (unsigned int)strlen(path);
    int i = find_name((const unsigned char *)path, n, 0);
    if (i < 0) return 0;
    if (release) endpoints[i].owner = 0;   /* getsockname still shows it */
    return 1;
}
