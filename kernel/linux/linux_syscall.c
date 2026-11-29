#include <stdint.h>
#include "linux_abi.h"
#include "linux_exec.h"
#include "linux_task.h"
#include "irq.h"
#include "version.h"
#include "rtc.h"
#include "linux_user.h"
#include "linux_memory.h"
#include "linux_tss.h"
#include "fs.h"
#include "permissions.h"
#include "barnix.h"
#include "keyboard.h"
#include "elf.h"
#include "memory.h"
#include "linux_tty.h"
#include "linux_net.h"
#include "net.h"
#include "linux_proc.h"
#include "linux_unix.h"
#include "linux_input.h"
#include "console_video.h"
#include "video_rgb.h"
#include "audio.h"
void net_random(void *out, unsigned int length);

/* A deliberately bounded, synchronous Linux i386 ABI. Unsupported operations
 * fail with ENOSYS; they must not report success without doing the work. */
enum { FD_COUNT = 64, FILE_COUNT = 256, PATH_SIZE = 512, EFAULT = 14, ENOENT = 2,
       EIO = 5, EACCES = 13, EMFILE = 24, ENOTTY = 25, ESPIPE = 29,
       EISDIR = 21, ENAMETOOLONG = 36, EFBIG = 27, EAGAIN = 11, ENFILE = 23 };
enum { O_ACCMODE = 3, O_WRONLY = 1, O_RDWR = 2, O_CREAT = 64,
       O_EXCL = 128, O_NOCTTY = 256, O_TRUNC = 512, O_APPEND = 1024, O_NONBLOCK = 2048,
       O_LARGEFILE = 32768, O_DIRECTORY = 65536, O_NOFOLLOW = 0400000, O_CLOEXEC = 02000000 };
enum { PIPE_SIZE = 4096, PIPE_COUNT = 64, IOV_MAX = 1024, PIPE_VECTORS = 64 };
enum { HARDWARE_FB = 1, HARDWARE_INPUT = 2, HARDWARE_DSP = 10 };
static int dsp_open;   /* /dev/dsp: its stream's rate, channels and sample format */
static unsigned int dsp_rate, dsp_channels, dsp_format, dsp_fresh;
enum { DSP_S16 = 1, DSP_U8, DSP_F32, DSP_S32 };
static unsigned int dsp_wav_channels;   /* channels in the data (dsp_channels: the first two of them) */
static unsigned int dsp_buffer_bytes = 65536, dsp_fragment_bytes = 4096, dsp_consumed_base;   /* SETFRAGMENT's ring; GETOPTR counts from RESET */
static unsigned int dsp_written;   /* frames written since RESET */
static unsigned int dsp_told_written = ~0U, dsp_told_played;   /* when poll last said "ready" */
typedef struct {
    unsigned int readers, writers, head, used;
    unsigned char data[PIPE_SIZE];
} Pipe;
/* Character devices under /dev (none for files, pipes and the terminal). */
enum { DEVICE_NULL = 1, DEVICE_ZERO, DEVICE_RANDOM, DEVICE_PASSWD, DEVICE_GROUP, DEVICE_RESOLV, DEVICE_HOSTS,
       DEVICE_PROC };   /* text made by the kernel from DEVICE_PASSWD on */
/* /etc files Linux programs expect, made when the disk has none: accounts
 * from Barnix's users, the DNS server from DHCP, localhost. */
static char passwd_text[2048], group_text[1024], resolv_text[64];
static const char *account_text(int device)
{
    if (device == DEVICE_HOSTS) return "127.0.0.1\tlocalhost\n::1\tlocalhost\n";
    if (device == DEVICE_RESOLV) {
        net_ensure();   /* the network up (DHCP), so the server is known */
        unsigned int dns = net_dns_server(), n = 0;
        memcpy(resolv_text, "nameserver ", 11); n = 11;
        for (int shift = 24; shift >= 0; shift -= 8) {
            unsigned int v = dns >> shift & 255;
            if (v >= 100) resolv_text[n++] = (char)('0' + v / 100);
            if (v >= 10) resolv_text[n++] = (char)('0' + v / 10 % 10);
            resolv_text[n++] = (char)('0' + v % 10);
            resolv_text[n++] = shift ? '.' : '\n';
        }
        resolv_text[n] = 0;
        return resolv_text;
    }
    const char *shell = fs_file_size("/usr/bin/bash") >= 0 ? "/usr/bin/bash" : "/usr/bin/bssh";
    permissions_linux_accounts(passwd_text, sizeof(passwd_text), group_text, sizeof(group_text), shell);
    return device == DEVICE_PASSWD ? passwd_text : group_text;
}
static int virtual_file(const char *path)
{
    int device = !strcmp(path, "/etc/passwd") ? DEVICE_PASSWD : !strcmp(path, "/etc/group") ? DEVICE_GROUP :
                 !strcmp(path, "/etc/resolv.conf") ? DEVICE_RESOLV : !strcmp(path, "/etc/hosts") ? DEVICE_HOSTS : 0;
    return device && fs_file_size(path) < 0 ? device : 0;
}
typedef struct {
    unsigned int refs, position, flags;
    int terminal, directory, device, event, semaphore, socket, local;   /* socket (IPv4), local (AF_UNIX): index + 1 */
    int epoll;   /* an epoll instance: index + 1 */
    int hardware;   /* HARDWARE_FB (/dev/fb0), HARDWARE_INPUT + n (/dev/input/eventN) */
    int handled;    /* handle is valid: reads go by inode, no path lookup */
    FsHandle handle;
    unsigned long long counter;   /* eventfd */
    Pipe *pipe;
    char name[PATH_SIZE];
} OpenFile;
typedef struct { unsigned int address, length; } IoVector;
/* Linux i386 stat64 layout: the 32-bit inode at 12 coexists with st_ino at 88. */
typedef struct __attribute__((packed)) {
    unsigned long long device;
    unsigned int pad1, inode_legacy, mode, links, uid, gid;
    unsigned long long rdevice;
    unsigned int pad2;
    unsigned long long size;
    unsigned int block_size;
    unsigned long long blocks;
    unsigned int atime, atime_nsec, mtime, mtime_nsec, ctime, ctime_nsec;
    unsigned long long inode;
} LinuxStat64;
_Static_assert(sizeof(LinuxStat64) == 96 &&
               __builtin_offsetof(LinuxStat64, size) == 44 &&
               __builtin_offsetof(LinuxStat64, inode) == 88, "Linux i386 stat64 layout");
/* A pipe transfer of a thread that had to wait (it goes on in linux_io_resume). */
typedef struct {
    int active, writing;
    unsigned int fd, table, count, index, offset, total, length;
    IoVector vectors[PIPE_VECTORS];
} PipeIo;
/* epoll: the descriptors one instance watches (level-triggered; EPOLLET
 * is reported like level, EPOLLONESHOT turns the entry off after once). */
enum { EPOLLS = 32, EPOLL_ITEMS = 64 };
typedef struct {
    int used;
    unsigned int table, count;   /* the file table whose descriptors these are */
    struct { int fd, off; unsigned int events; unsigned long long data; } items[EPOLL_ITEMS];
} Epoll;
/* Taken at boot (linux_state_init): too big for the kernel's bss. A table
 * is a process's file descriptors (threads with CLONE_FILES share one). */
typedef struct {
    Pipe pipes[PIPE_COUNT];
    PipeIo pending_io[LINUX_TASK_LIMIT];
    OpenFile descriptions[FILE_COUNT];
    char exe[LINUX_TASK_LIMIT][PATH_SIZE];   /* /proc/self/exe */
    char cmdline[LINUX_TASK_LIMIT][PATH_SIZE];   /* /proc/PID/cmdline */
    unsigned int cmdline_size[LINUX_TASK_LIMIT];
    OpenFile *table[LINUX_TASK_LIMIT][FD_COUNT];
    unsigned int table_flags[LINUX_TASK_LIMIT][FD_COUNT];
    unsigned int umask[LINUX_TASK_LIMIT];
    Epoll epolls[EPOLLS];
} FileState;
static FileState *state;
static unsigned int file_task, io_slot;   /* the running thread's table and slot */
static unsigned int clock_calls;
#define pipes state->pipes
#define pending_io state->pending_io
#define descriptions state->descriptions
#define task_exe state->exe
#define task_umask state->umask
#define files state->table[file_task]
#define descriptor_flags state->table_flags[file_task]

int linux_files_state_init(void)
{
    if (!state) state = memory_kernel_alloc(sizeof(FileState));
    return state && !linux_proc_init() && !linux_unix_init() ? 0 : -12;
}
void linux_syscall_reset(void)
{
    linux_net_reset();
    linux_unix_reset();
    linux_input_reset();
    linux_dsp_reset();
    clock_calls = 0;
    memset(state, 0, sizeof(*state));
    for (unsigned int slot = 0; slot < LINUX_TASK_LIMIT; slot++) task_umask[slot] = 022;
    file_task = io_slot = 0;
    for (int i = 0; i < 3; i++) {
        files[i] = &descriptions[i];
        files[i]->refs = 1;
        files[i]->terminal = 1;
        files[i]->flags = i ? O_RDWR : O_RDWR;
    }
}
static OpenFile *get_file(unsigned int fd)
{ return fd < FD_COUNT ? files[fd] : 0; }
static int free_fd(unsigned int minimum)
{
    for (unsigned int i = minimum; i < FD_COUNT; i++) if (!files[i]) return i;
    return -EMFILE;
}
static int close_fd(unsigned int fd)
{
    OpenFile *file = get_file(fd);
    if (!file) return -LINUX_EBADF;
    if (!--file->refs && file->pipe) {
        if (file->flags & O_ACCMODE) file->pipe->writers--;
        else file->pipe->readers--;
        linux_io_event();
    }
    if (!file->refs && file->socket) { linux_net_close(file->socket - 1); file->socket = 0; }
    if (!file->refs && file->local) { linux_unix_close(file->local - 1); file->local = 0; }
    if (!file->refs && file->epoll) { state->epolls[file->epoll - 1].used = 0; file->epoll = 0; }
    if (!file->refs && file->hardware == HARDWARE_DSP) { audio_stream_close(); dsp_open = 0; file->hardware = 0; }
    if (!file->refs && file->hardware >= HARDWARE_INPUT) { linux_input_close((unsigned int)file->hardware - HARDWARE_INPUT); file->hardware = 0; }
    files[fd] = 0; descriptor_flags[fd] = 0;
    return 0;
}
void linux_syscall_exec(void)
{
    for (unsigned int fd = 0; fd < FD_COUNT; fd++)
        if (files[fd] && (descriptor_flags[fd] & 1)) close_fd(fd);
}
void linux_files_switch(unsigned int table, unsigned int slot) { file_task = table; io_slot = slot; }
/* The running program's file, for /proc/self/exe (exec and the first launch). */
void linux_syscall_set_exe(const char *path)
{
    char full[PATH_SIZE];
    if (path[0] != '/' && fs_getcwd(full, sizeof(full)) >= 0) {   /* readlink(/proc/self/exe) must be absolute: glibc takes its origin from it */
        unsigned int base = strlen(full);
        if (base && full[base - 1] == '/') base--;
        if (base + 1 + strlen(path) < sizeof(full)) {
            full[base] = '/'; strcpy(full + base + 1, path);
            path = full;
        }
    }
    unsigned int n = strlen(path);
    if (n >= PATH_SIZE) n = PATH_SIZE - 1;
    memcpy(task_exe[file_task], path, n); task_exe[file_task][n] = 0;
}
void linux_syscall_set_cmdline(const char *arguments, unsigned int size)
{
    if (size > PATH_SIZE) size = PATH_SIZE;
    memcpy(state->cmdline[file_task], arguments, size); state->cmdline_size[file_task] = size;
}
int linux_files_terminal(unsigned int fd) { OpenFile *file = fd < FD_COUNT ? files[fd] : 0; return file && file->terminal; }
const char *linux_files_exe(unsigned int table) { return table < LINUX_TASK_LIMIT ? task_exe[table] : ""; }
unsigned int linux_files_cmdline(unsigned int table, const char **arguments)
{
    if (table >= LINUX_TASK_LIMIT) return 0;
    *arguments = state->cmdline[table];
    return state->cmdline_size[table];
}
unsigned int linux_files_umask(unsigned int table) { return table < LINUX_TASK_LIMIT ? task_umask[table] : 022; }
/* /proc/PID/fd/N: what the descriptor is. */
int linux_files_link(unsigned int table, unsigned int fd, char *out)
{
    OpenFile *file = table < LINUX_TASK_LIMIT && fd < FD_COUNT ? state->table[table][fd] : 0;
    if (!file) return -ENOENT;
    if (file->terminal) strcpy(out, "/dev/tty");
    else if (file->pipe) { strcpy(out, "pipe:["); itoa((int)(file->pipe - pipes) + 1, out + 6); strcat(out, "]"); }
    else if (file->socket || file->local) { strcpy(out, "socket:["); itoa(file->socket + 100 * file->local, out + 8); strcat(out, "]"); }
    else strcpy(out, file->name);
    return 0;
}
void linux_files_fork(unsigned int parent, unsigned int child)
{
    task_umask[child] = task_umask[parent];
    memcpy(task_exe[child], task_exe[parent], PATH_SIZE);
    memcpy(state->cmdline[child], state->cmdline[parent], PATH_SIZE);
    state->cmdline_size[child] = state->cmdline_size[parent];
    for (unsigned int fd = 0; fd < FD_COUNT; fd++) {
        state->table[child][fd] = state->table[parent][fd];
        state->table_flags[child][fd] = state->table_flags[parent][fd];
        if (state->table[child][fd]) state->table[child][fd]->refs++;
    }
}
/* Milliseconds for the clocks: the timer's since boot when it runs, else one
 * per call (time still moves for a program that waits on it). */
static unsigned int clock_ms(void)
{
    return irq_timer_active() ? irq_ticks() : clock_calls++;
}
/* The date: the real-time clock when it holds one, else a fixed 2026 day
 * plus the given milliseconds. */
static void realtime(unsigned int tick, unsigned int *seconds, unsigned int *milliseconds)
{
    rtc_unix_time_ms(seconds, milliseconds);
    if (!*seconds) { *seconds = 1790000000U + tick / 1000; *milliseconds = tick % 1000; }
}
void linux_files_exit(unsigned int table)
{
    unsigned int previous = file_task; file_task = table;
    for (unsigned int fd = 0; fd < FD_COUNT; fd++) if (files[fd]) close_fd(fd);
    file_task = previous;
}
static int create_pipe(unsigned int address, unsigned int flags)
{
    if (flags & ~(O_NONBLOCK | O_CLOEXEC)) return -LINUX_EINVAL;
    if (!linux_user_range(address, 8)) return -EFAULT;
    int fds[2], found = 0;
    for (int i = 0; i < FD_COUNT && found < 2; i++)
        if (!files[i]) fds[found++] = i;
    if (found != 2) return -EMFILE;
    OpenFile *ends[2]; found = 0;
    for (unsigned int i = 0; i < FILE_COUNT && found < 2; i++)
        if (!descriptions[i].refs) ends[found++] = &descriptions[i];
    if (found != 2) return -ENFILE;
    Pipe *pipe = 0;
    for (unsigned int i = 0; i < PIPE_COUNT; i++)
        if (!pipes[i].readers && !pipes[i].writers) { pipe = &pipes[i]; break; }
    if (!pipe) return -ENFILE;
    /* Nothing is published until both descriptors and the buffer are ready. */
    pipe->head = pipe->used = 0;
    pipe->readers = pipe->writers = 1;
    for (unsigned int i = 0; i < 2; i++) {
        memset(ends[i], 0, sizeof(*ends[i]));
        ends[i]->refs = 1; ends[i]->pipe = pipe;
        ends[i]->flags = (i ? O_WRONLY : 0) | (flags & O_NONBLOCK);
        files[fds[i]] = ends[i];
        descriptor_flags[fds[i]] = (flags & O_CLOEXEC) ? 1 : 0;
    }
    memcpy((void *)(uintptr_t)address, fds, sizeof(fds));
    return 0;
}
void linux_io_debug(unsigned int slot, unsigned int table)
{
    PipeIo *io = &pending_io[slot];
    OpenFile *file = io->fd < FD_COUNT ? state->table[table][io->fd] : 0;
    char text[80] = "[io active _ fd __ writing _ pipe _ used ____ writers __]\n";
    text[11] = (char)('0' + io->active); text[16] = (char)('0' + io->fd / 10 % 10); text[17] = (char)('0' + io->fd % 10);
    text[27] = (char)('0' + io->writing); text[34] = file && file->pipe ? '1' : '0';
    unsigned int used = file && file->pipe ? file->pipe->used : 0, writers = file && file->pipe ? file->pipe->writers : 0;
    for (int d = 3; d >= 0; d--, used /= 10) text[41 + d] = (char)('0' + used % 10);
    text[54] = (char)('0' + writers / 10 % 10); text[55] = (char)('0' + writers % 10);
    for (const char *q = text; *q; q++) __asm__ volatile("outb %0, %1" : : "a"(*q), "Nd"((unsigned short)0xe9));
}
int linux_io_cancel(unsigned int slot)
{
    PipeIo *io = &pending_io[slot];
    io->active = 0;
    return (int)io->total;
}
int linux_io_ready(unsigned int slot, unsigned int table)
{
    PipeIo *io = &pending_io[slot];
    if (!io->active) return 0;
    OpenFile *file = state->table[table][io->fd];
    if (!file || !file->pipe) return 1;
    Pipe *pipe = file->pipe;
    if (file->flags & O_NONBLOCK) return 1;
    if (!io->writing) return pipe->used || !pipe->writers;
    unsigned int need = io->length <= PIPE_SIZE ? io->length : 1;
    return !pipe->readers || PIPE_SIZE - pipe->used >= need;
}
int linux_io_resume(void)
{
    PipeIo *io = &pending_io[io_slot];
    OpenFile *file = get_file(io->fd);
    if (!file || !file->pipe) { io->active = 0; return -LINUX_EBADF; }
    Pipe *pipe = file->pipe;
    int result;
    if (io->writing && !pipe->readers) {
        /* Signal handlers/masks are not implemented: use SIGPIPE's default
         * action, including when the reader disappears during a large write. */
        result = LINUX_IO_SIGPIPE;
        goto done;
    }
    if (!io->writing && !pipe->used && !pipe->writers) { result = 0; goto done; }
    unsigned int available = io->writing ? PIPE_SIZE - pipe->used : pipe->used;
    if (!available || (io->writing && io->length <= PIPE_SIZE && available < io->length)) {
        if (!(file->flags & O_NONBLOCK)) return LINUX_IO_WAIT;
        result = io->total ? (int)io->total : -EAGAIN;
        goto done;
    }
    unsigned int remaining = io->length - io->total;
    if (available > remaining) available = remaining;
    while (available) {
        IoVector *vector = &io->vectors[io->index];
        if (io->offset == vector->length) { io->index++; io->offset = 0; continue; }
        unsigned int position = io->writing ? (pipe->head + pipe->used) % PIPE_SIZE : pipe->head;
        unsigned int chunk = vector->length - io->offset;
        if (chunk > available) chunk = available;
        if (chunk > PIPE_SIZE - position) chunk = PIPE_SIZE - position;
        void *user = (void *)(uintptr_t)(vector->address + io->offset);
        if (io->writing) {
            memcpy(pipe->data + position, user, chunk);
            pipe->used += chunk;
        } else {
            memcpy(user, pipe->data + position, chunk);
            pipe->used -= chunk;
            pipe->head = (position + chunk) % PIPE_SIZE;
        }
        available -= chunk; io->offset += chunk; io->total += chunk;
        linux_io_event();
    }
    if (io->writing && io->total < io->length && !(file->flags & O_NONBLOCK))
        return LINUX_IO_WAIT;
    result = io->total;
done:
    io->active = 0;
    return result;
}
static int pipe_transfer(unsigned int fd, unsigned int address, unsigned int count,
                         int writing, int vectored)
{
    OpenFile *file = get_file(fd);
    if (writing ? !(file->flags & O_ACCMODE) : (file->flags & O_ACCMODE) == O_WRONLY)
        return -LINUX_EBADF;
    PipeIo *io = &pending_io[io_slot];
    io->active = 0;
    io->fd = fd; io->writing = writing; io->table = file_task;
    if (vectored && count > IOV_MAX) return -LINUX_EINVAL;
    if (vectored && count > PIPE_VECTORS) count = PIPE_VECTORS;   /* a partial transfer */
    io->count = vectored ? count : 1;
    io->index = io->offset = io->total = io->length = 0;
    if (vectored) {
        if (count > IOV_MAX) return -LINUX_EINVAL;
        if (count && !linux_user_range(address, count * sizeof(IoVector))) return -EFAULT;
        if (count) memcpy(io->vectors, (const void *)(uintptr_t)address, count * sizeof(IoVector));
    } else io->vectors[0] = (IoVector){address, count};
    for (unsigned int i = 0; i < io->count; i++) {
        IoVector *v = &io->vectors[i];
        if (v->length > 0x7fffffffU - io->length) return -LINUX_EINVAL;
        if (v->length && !linux_user_range(v->address, v->length)) return -EFAULT;
        io->length += v->length;
    }
    if (!io->length) return 0;
    io->active = 1;
    return linux_io_resume();
}
static int copy_path(char *out, unsigned int address)
{
    for (unsigned int i = 0; i < PATH_SIZE; i++) {
        if (!linux_user_range(address, 1)) return -EFAULT;
        out[i] = *(const char *)(uintptr_t)address++;
        if (!out[i]) return i ? 0 : -ENOENT;
    }
    return -ENAMETOOLONG;
}
static int copy_stat64(unsigned int address, const FsFileInfo *info);
/* A path for the file system: user path, relative ones against dirfd
 * (AT_FDCWD = -100: the working folder). With allow_empty an empty path
 * names dirfd itself (AT_EMPTY_PATH). */
static int path_at(char *out, unsigned int dirfd, unsigned int address, int allow_empty)
{
    if (!linux_user_range(address, 1)) return -EFAULT;
    if (!*(const char *)(uintptr_t)address && allow_empty) {
        OpenFile *file = dirfd == (unsigned int)-100 ? 0 : get_file(dirfd);
        if (dirfd == (unsigned int)-100) return fs_getcwd(out, PATH_SIZE) < 0 ? -ENOENT : 0;
        if (!file || !file->name[0]) return -LINUX_EBADF;
        strcpy(out, file->name);
        return 0;
    }
    char path[PATH_SIZE];
    int error = copy_path(path, address);
    if (error) return error;
    unsigned int length = strlen(path), given = length;
    while (length > 1 && path[length - 1] == '/') path[--length] = 0;   /* "dir/" names dir */
    /* "/proc/self/" goes through the link: "/proc/self/." */
    if (length < given && length + 2 < PATH_SIZE && !strncmp(path, "/proc/", 6)) strcat(path, "/.");
    if (path[0] == '/') { strcpy(out, path); return 0; }
    char base[PATH_SIZE];
    if (dirfd == (unsigned int)-100) {
        if (fs_getcwd(base, sizeof(base)) < 0) return -ENOENT;
    } else {
        OpenFile *file = get_file(dirfd);
        if (!file) return -LINUX_EBADF;
        if (!file->directory) return -20;   /* ENOTDIR */
        strcpy(base, file->name);
    }
    unsigned int n = strlen(base);
    if (n > 1) base[n++] = '/';
    if (n + strlen(path) >= PATH_SIZE) return -ENAMETOOLONG;
    strcpy(base + n, path);
    strcpy(out, base);
    return 0;
}
/* /proc (linux_proc.c) and /dev/fd: the kind (0: a disk path, which may
 * have come out of a /proc link and is now in path), with *own set when
 * path names a descriptor of the running process (/proc/self/fd/1). */
static int proc_path(char *path, int follow, int *own)
{
    *own = -1;
    static const char *const standard[3] = {"/dev/stdin", "/dev/stdout", "/dev/stderr"};
    for (int i = 0; i < 3; i++)
        if (!strcmp(path, standard[i])) { strcpy(path, "/proc/self/fd/"); path[14] = (char)('0' + i); path[15] = 0; }
    if (!strncmp(path, "/dev/fd", 7) && (!path[7] || path[7] == '/')) {
        char rest[PATH_SIZE];
        strcpy(rest, path + 7);
        strcpy(path, "/proc/self/fd"); strcat(path, rest);
    }
    if (strncmp(path, "/proc", 5) || (path[5] && path[5] != '/')) return 0;
    char out[PATH_SIZE];
    int kind = linux_proc_lookup(path, 0, out);
    if (kind == LINUX_PROC_LINK) {
        /* "/proc/<this process>/fd/<n>" */
        const char *q = out + 6;
        int pid = 0, fd = 0;
        while (*q >= '0' && *q <= '9') pid = pid * 10 + (*q++ - '0');
        if (pid && pid == linux_task_pid() && !strncmp(q, "/fd/", 4) && q[4]) {
            for (q += 4; *q >= '0' && *q <= '9'; q++) fd = fd * 10 + (*q - '0');
            if (!*q && get_file((unsigned int)fd)) *own = fd;
        }
        if (follow && *own < 0) kind = linux_proc_lookup(path, 1, out);
    }
    if (kind >= 0) strcpy(path, out);
    return kind;
}
static int stat_descriptor(unsigned int fd, unsigned int address);
static int hardware_path(const char *path);
static int linux_screen(unsigned int *physical, unsigned int *width, unsigned int *height,
                        unsigned int *pitch, unsigned int *bits, unsigned int *shifts);
static int stat_path(const char *original, unsigned int address, int follow)
{
    FsFileInfo info;
    memset(&info, 0, sizeof(info));
    char path[PATH_SIZE];
    strcpy(path, original);
    int own, kind = proc_path(path, follow, &own);
    if (kind < 0) return kind;
    if (own >= 0 && follow) return stat_descriptor((unsigned int)own, address);
    if (kind) {
        unsigned int hash = 5381;
        for (const char *q = path; *q; q++) hash = hash * 33 + (unsigned char)*q;
        info.inode = hash | 1; info.links = kind == LINUX_PROC_DIR ? 2 : 1;
        info.uid = info.gid = permissions_uid();
        info.mode = kind == LINUX_PROC_DIR ? 0040555 : kind == LINUX_PROC_FILE ? 0100444 : 0120777;
        char target[PATH_SIZE];
        if (kind == LINUX_PROC_LINK && !linux_proc_link(path, target)) info.size = strlen(target);
        return copy_stat64(address, &info);
    }
    if (!strcmp(path, "/dev/null") || !strcmp(path, "/dev/zero") || !strcmp(path, "/dev/urandom") ||
        !strcmp(path, "/dev/random") || !strcmp(path, "/dev/tty") || hardware_path(path) ||
        !strcmp(path, "/dev/tty0") || !strcmp(path, "/dev/tty1") || !strcmp(path, "/dev/console")) {
        info.mode = 0020666; info.links = 1; info.inode = 1;
        int error = copy_stat64(address, &info);
        int hardware = hardware_path(path);   /* major, minor: fb 29:0, input 13:64+n, tty 4:n, mem 1:n */
        unsigned int device = hardware == HARDWARE_DSP ? 14U << 8 | 3 : hardware == HARDWARE_FB ? 29U << 8 : hardware ? 13U << 8 | (64U + (unsigned int)hardware - HARDWARE_INPUT) :
                              !strncmp(path, "/dev/tty", 8) && path[8] ? 4U << 8 | (unsigned int)(path[8] - '0') :
                              !strcmp(path, "/dev/tty") ? 5U << 8 : !strcmp(path, "/dev/console") ? 5U << 8 | 1 :
                              !strcmp(path, "/dev/null") ? 1U << 8 | 3 : !strcmp(path, "/dev/zero") ? 1U << 8 | 5 : 1U << 8 | 9;
        if (!error) memcpy((void *)(uintptr_t)(address + 32), &device, 4);   /* st_rdev */
        return error;
    }
    if (virtual_file(path)) {
        info.mode = 0100644; info.links = 1; info.inode = 1;
        info.size = strlen(account_text(virtual_file(path)));
        return copy_stat64(address, &info);
    }
    if (linux_unix_bound(path, 0) && fs_link_info(path, &info)) {   /* a socket's name, kept by the kernel */
        memset(&info, 0, sizeof(info));
        info.mode = 0140777; info.links = 1; info.inode = 7; info.uid = info.gid = permissions_uid();
        return copy_stat64(address, &info);
    }
    if (!strcmp(path, "/dev")) {
        if (fs_file_info(path, &info)) { info.mode = 0040755; info.links = 2; info.inode = 1; }
        return copy_stat64(address, &info);
    }
    int error = follow ? fs_file_info(path, &info) : fs_link_info(path, &info);
    if (error) return error == -EACCES ? error : -ENOENT;
    return copy_stat64(address, &info);
}
static int copy_stat64(unsigned int address, const FsFileInfo *info)
{
    if (!linux_user_range(address, sizeof(LinuxStat64))) return -EFAULT;
    LinuxStat64 stat;
    memset(&stat, 0, sizeof(stat));
    stat.device = 1;
    stat.inode_legacy = info->inode;
    stat.inode = info->inode;
    stat.mode = info->mode;
    stat.links = info->links;
    stat.uid = info->uid;
    stat.gid = info->gid;
    stat.size = info->size;
    stat.block_size = 1024;
    stat.blocks = info->blocks;
    stat.atime = info->atime;
    stat.mtime = info->mtime;
    stat.ctime = info->ctime;
    memcpy((void *)(uintptr_t)address, &stat, sizeof(stat));
    return 0;
}
static int stat_descriptor(unsigned int fd, unsigned int address)
{
    OpenFile *file = get_file(fd);
    if (!file) return -LINUX_EBADF;
    FsFileInfo info;
    memset(&info, 0, sizeof(info));
    if (file->device == DEVICE_PROC) return stat_path(file->name, address, 0);
    if (file->hardware) return stat_path(file->name, address, 1);   /* the device node, with its numbers */
    if (file->socket || file->local) { info.mode = 0140777; info.links = 1; info.inode = 1; }
    else if (file->device >= DEVICE_PASSWD) { info.mode = 0100644; info.links = 1; info.inode = 1; info.size = strlen(account_text(file->device)); }
    else if (file->terminal || file->device) { info.mode = 0020666; info.links = 1; info.inode = 1; }
    else if (file->pipe) { info.mode = 0010600; info.links = 1; info.size = file->pipe->used; }
    else if (file->event) { info.mode = 0100600; info.links = 1; info.inode = 1; }
    else {
        int error = fs_file_info(file->name, &info);
        if (error) return error == -EACCES ? error : -EIO;
    }
    return copy_stat64(address, &info);
}
/* getdents of a /proc folder: wide records are linux_dirent64. */
static int proc_getdents(OpenFile *file, unsigned char *out, unsigned int capacity, int wide)
{
    unsigned int at = 0;
    for (;;) {
        char name[PATH_SIZE];
        unsigned int type;
        int found = linux_proc_entry(file->name, file->position, name, &type);
        if (found < 0) return at ? (int)at : -ENOENT;
        if (!found) return (int)at;
        unsigned int length = strlen(name), inode = file->position + 2;
        unsigned int need = wide ? (19 + length + 1 + 7) & ~7U : (10 + length + 2 + 3) & ~3U;
        if (at + need > capacity) return at ? (int)at : -LINUX_EINVAL;
        unsigned char *r = out + at;
        unsigned int next = file->position + 1;
        memset(r, 0, need);
        if (wide) {
            memcpy(r, &inode, 4); memcpy(r + 8, &next, 4);
            r[16] = (unsigned char)need; r[17] = (unsigned char)(need >> 8); r[18] = (unsigned char)type;
            memcpy(r + 19, name, length);
        } else {
            memcpy(r, &inode, 4); memcpy(r + 4, &next, 4);
            r[8] = (unsigned char)need; r[9] = (unsigned char)(need >> 8);
            memcpy(r + 10, name, length);
            r[need - 1] = (unsigned char)type;
        }
        at += need; file->position = next;
    }
}
static int copy_stat64(unsigned int address, const FsFileInfo *info);
/* open(): regular files, folders and the /dev devices. */
static int open_path(char *path, unsigned int b, unsigned int create_mode)
{
    if ((b & O_ACCMODE) == 3) return -LINUX_EINVAL;
    int fd = free_fd(0);
    if (fd < 0) return fd;
    OpenFile *file = 0;
    for (int i = 0; i < FILE_COUNT; i++) if (!descriptions[i].refs) { file = &descriptions[i]; break; }
    if (!file) return -ENFILE;
    int own, kind = proc_path(path, !(b & O_NOFOLLOW), &own);
    if (kind < 0) return kind;
    if (own >= 0) {   /* /dev/stdin, /proc/self/fd/N: that descriptor again */
        files[fd] = files[own]; files[fd]->refs++;
        descriptor_flags[fd] = (b & O_CLOEXEC) ? 1 : 0;
        return fd;
    }
    if (kind) {
        if (kind == LINUX_PROC_LINK) return -40;   /* O_NOFOLLOW on a link: ELOOP */
        if (kind == LINUX_PROC_DIR ? (b & O_ACCMODE) || (b & O_CREAT) : 0) return -EISDIR;
        if (kind == LINUX_PROC_FILE && ((b & O_ACCMODE) || (b & O_CREAT))) return -EACCES;
        if (kind == LINUX_PROC_FILE && (b & O_DIRECTORY)) return -20;
        memset(file, 0, sizeof(*file));
        file->refs = 1; file->flags = b & (O_ACCMODE | O_NONBLOCK | O_LARGEFILE | O_DIRECTORY);
        file->device = DEVICE_PROC; file->directory = kind == LINUX_PROC_DIR;
        strcpy(file->name, path);
        files[fd] = file;
        descriptor_flags[fd] = (b & O_CLOEXEC) ? 1 : 0;
        return fd;
    }
    int hardware = hardware_path(path);
    if (hardware) {
        if (hardware == HARDWARE_DSP) {   /* one stream: 48 kHz 16-bit stereo until set otherwise */
            if (dsp_open) return -16;   /* EBUSY */
            if (audio_stream_open(48000, 2)) return -19;
            dsp_open = 1; dsp_rate = 48000; dsp_channels = dsp_wav_channels = 2; dsp_format = DSP_S16; dsp_fresh = 1;
            dsp_written = 0; dsp_consumed_base = 0; dsp_buffer_bytes = 65536; dsp_fragment_bytes = 4096; dsp_told_written = ~0U;
        }
        else if (hardware >= HARDWARE_INPUT && linux_input_open((unsigned int)hardware - HARDWARE_INPUT)) return -ENOENT;
        if (hardware == HARDWARE_FB) { unsigned int f[8]; if (linux_screen(f, f + 1, f + 2, f + 3, f + 4, f + 5)) return -19; }
        memset(file, 0, sizeof(*file));
        file->refs = 1; file->flags = b & (O_ACCMODE | O_NONBLOCK);
        file->hardware = hardware;
        strcpy(file->name, path);
        files[fd] = file;
        descriptor_flags[fd] = (b & O_CLOEXEC) ? 1 : 0;
        return fd;
    }
    int device = !strcmp(path, "/dev/null") ? DEVICE_NULL : !strcmp(path, "/dev/zero") ? DEVICE_ZERO :
                 !strcmp(path, "/dev/urandom") || !strcmp(path, "/dev/random") ? DEVICE_RANDOM : 0;
    int terminal = !strcmp(path, "/dev/tty") || !strcmp(path, "/dev/console") || !strcmp(path, "/dev/tty0") ||
                   !strcmp(path, "/dev/tty1");
    if (!device && virtual_file(path)) {
        if (b & O_ACCMODE) return -EACCES;
        device = virtual_file(path);
    }
    if (!device && !terminal) {
        if (((b & O_ACCMODE) != 1 && !check_permission(path,'r')) ||
            ((b & O_ACCMODE) != 0 && !check_permission(path,'w'))) return -13;
        int directory = fs_is_dir(path);
        if (directory && ((b & O_ACCMODE) || (b & (O_CREAT | O_TRUNC)))) return -EISDIR;
        int size = directory ? 0 : fs_file_size(path);
        if ((b & O_DIRECTORY) && !directory) return size < 0 ? -ENOENT : -20;
        if ((size >= 0 || directory) && (b & O_CREAT) && (b & O_EXCL)) return -17;
        if (size < 0 && !directory) {
            if (!(b & O_CREAT)) return -ENOENT;
            char parent[PATH_SIZE]; strcpy(parent, path);
            char *slash = 0;
            for (char *q = parent; *q; q++) if (*q == '/') slash = q;
            if (slash) { if (slash == parent) slash[1] = 0; else *slash = 0; }
            if (slash && !fs_is_dir(parent)) return fs_file_size(parent) >= 0 ? -20 : -ENOENT;   /* git mkdirs then */
            if (fs_write(path, "", 0)) return -EIO;
            if (fs_chmod(path, (create_mode & 0777U) & ~task_umask[file_task])) return -EIO;
        }
        if ((b & O_TRUNC) && (b & O_ACCMODE) && fs_write(path, "", 0)) return -EIO;
        memset(file, 0, sizeof(*file));
        file->directory = directory;
    } else memset(file, 0, sizeof(*file));
    file->refs = 1; file->flags = b & (O_ACCMODE | O_APPEND | O_NONBLOCK | O_LARGEFILE | O_DIRECTORY);
    file->device = device; file->terminal = terminal;
    strcpy(file->name, path);
    if (!device && !terminal && !file->directory && (b & O_ACCMODE) != O_WRONLY)
        file->handled = !fs_open_read(path, &file->handle);
    files[fd] = file;
    descriptor_flags[fd] = (b & O_CLOEXEC) ? 1 : 0;
    return fd;
}
/* The screen for /dev/fb0: the boot framebuffer (UEFI) or, on a BIOS boot,
 * QEMU's Bochs adapter switched to graphics; linux_screen_release goes back. */
static int screen_graphics;
static int linux_screen(unsigned int *physical, unsigned int *width, unsigned int *height,
                        unsigned int *pitch, unsigned int *bits, unsigned int *shifts)
{
    if (!console_framebuffer(physical, width, height, pitch, bits, shifts)) return 0;
    if (video_linux_framebuffer(physical, width, height, pitch)) return -1;
    screen_graphics = 1;
    *bits = 32; shifts[0] = 16; shifts[1] = 8; shifts[2] = 0;
    return 0;
}
void linux_screen_release(void)
{
    if (screen_graphics) { screen_graphics = 0; video_leave(); }
}
/* The devices of the screen and input (linux_input.c): 0 for other paths. */
static int hardware_path(const char *path)
{
    if (!strcmp(path, "/dev/fb0")) return HARDWARE_FB;
    if (!strcmp(path, "/dev/input/event0")) return HARDWARE_INPUT;
    if (!strcmp(path, "/dev/input/event1")) return HARDWARE_INPUT + 1;
    if (!strcmp(path, "/dev/dsp") || !strcmp(path, "/dev/audio")) return HARDWARE_DSP;
    return 0;
}
/* /dev/dsp (OSS): one stream of 16-bit samples into the Barnix mixer. */
void linux_dsp_reset(void) { if (dsp_open) audio_stream_close(); dsp_open = 0; }
/* A WAV header first (ALSA's file plugin, aplay > /dev/dsp): its format. */
static unsigned int dsp_header(const unsigned char *data, unsigned int count)
{
    if (count < 44 || memcmp(data, "RIFF", 4) || memcmp(data + 8, "WAVE", 4)) return 0;
    unsigned int at = 12;
    while (at + 8 <= count) {
        unsigned int size = data[at + 4] | data[at + 5] << 8 | data[at + 6] << 16 | (unsigned int)data[at + 7] << 24;
        if (!memcmp(data + at, "fmt ", 4) && at + 24 <= count) {
            unsigned int tag = data[at + 8] | data[at + 9] << 8, channels = data[at + 10] | data[at + 11] << 8;
            unsigned int rate = data[at + 12] | data[at + 13] << 8 | data[at + 14] << 16 | (unsigned int)data[at + 15] << 24;
            unsigned int bits = data[at + 22] | data[at + 23] << 8;
            if (tag == 0xfffe && at + 40 <= count) tag = data[at + 32] | data[at + 33] << 8;   /* EXTENSIBLE */
            dsp_format = tag == 3 && bits == 32 ? DSP_F32 : bits == 8 ? DSP_U8 : bits == 32 ? DSP_S32 : DSP_S16;
            dsp_channels = channels >= 2 ? 2 : 1;   /* more channels: the first two */
            dsp_rate = rate < 4000 ? 4000 : rate > 96000 ? 96000 : rate;
            dsp_wav_channels = channels ? channels : 1;
            audio_stream_open(dsp_rate, dsp_channels);
        }
        if (!memcmp(data + at, "data", 4)) return at + 8;
        if (size > count) break;
        at += 8 + ((size + 1) & ~1U);
    }
    return 0;
}
/* Room for a fragment in the ring the program sees (SETFRAGMENT). ALSA's
 * plugin waits until its own threshold (a period) is free: a writer told
 * "ready" that wrote nothing is told so again only after the card played
 * another fragment, or its wait loop would spin without sleeping. */
static int dsp_ready(int telling)
{
    unsigned int frame = (dsp_format == DSP_U8 ? 1 : dsp_format == DSP_S16 ? 2 : 4) * dsp_wav_channels;
    unsigned int played = audio_stream_consumed() - dsp_consumed_base, pending = dsp_written - played;
    if (dsp_written < played) pending = 0;
    if (!audio_stream_space() || pending * frame + dsp_fragment_bytes > dsp_buffer_bytes) return 0;
    if (dsp_told_written == dsp_written &&   /* nothing written since "ready": */
        (pending ? (played - dsp_told_played) * frame < dsp_fragment_bytes   /* a fragment more played, */
                 : played == dsp_told_played)) return 0;                       /* or the last of it (a drain) */
    if (telling) { dsp_told_written = dsp_written; dsp_told_played = played; }
    return 1;
}
static int dsp_writable(void) { return dsp_ready(1); }
/* The timer: 1 when /dev/dsp just got room (its writer waits in poll). */
int linux_dsp_active(void)
{
    static int was;
    if (!dsp_open) return was = 0;
    int now = dsp_ready(0), woke = now && !was;
    was = now;
    return woke;
}
static int dsp_write(const unsigned char *data, unsigned int count, int nonblocking)
{
    unsigned int skip = 0;
    if (dsp_fresh) { dsp_fresh = 0; dsp_wav_channels = dsp_channels; skip = dsp_header(data, count); }
    unsigned int sample = dsp_format == DSP_U8 ? 1 : dsp_format == DSP_S16 ? 2 : 4;
    unsigned int frame = sample * dsp_wav_channels, frames = (count - skip) / frame;
    if (!frames) return (int)count;   /* only a header, or part of a frame: taken */
    if (frames > 2048) frames = 2048;
    static short converted[2048 * 2];
    const unsigned char *in = data + skip;
    for (unsigned int f = 0; f < frames; f++)
        for (unsigned int c = 0; c < dsp_channels; c++) {
            const unsigned char *p = in + f * frame + c * sample;
            int v;
            if (dsp_format == DSP_U8) v = (p[0] - 128) << 8;
            else if (dsp_format == DSP_S16) v = (short)(p[0] | p[1] << 8);
            else if (dsp_format == DSP_S32) v = (int)(p[0] | p[1] << 8 | p[2] << 16 | (unsigned int)p[3] << 24) >> 16;
            else {   /* float -1..1, without the FPU (the kernel keeps away from it) */
                unsigned int bits = p[0] | p[1] << 8 | p[2] << 16 | (unsigned int)p[3] << 24;
                int exponent = (int)(bits >> 23 & 255) - 127;
                unsigned int mantissa = (bits & 0x7fffffU) | 0x800000U, shift = (unsigned int)(8 - exponent);
                v = exponent >= 0 ? 32767 : shift >= 32 ? 0 : (int)(mantissa >> shift);   /* x 2^15 */
                if (v > 32767) v = 32767;
                if (bits >> 31) v = -v;
            }
            converted[f * dsp_channels + c] = (short)v;
        }
    unsigned int taken = audio_stream_write(converted, frames);
    dsp_written += taken;
    if (taken) return (int)(skip + taken * frame);
    if (nonblocking) return -EAGAIN;
    linux_io_deadline = linux_task_deadline(10);   /* the card plays about 10 ms meanwhile */
    return LINUX_IO_BLOCK;
}
static int dsp_ioctl(unsigned int request, unsigned int argument)
{
    unsigned int value = 0;
    int in = (request >> 30) & 1, out = (request >> 30) & 2;   /* _IOW writes the argument, _IOR reads it */
    if ((in || out) && !linux_user_range(argument, (request >> 16) & 0x3fff)) return -EFAULT;
    if (in) memcpy(&value, (const void *)(uintptr_t)argument, 4);
    switch (request & 0xffff) {
    case 0x5000:   /* RESET: what waits is dropped, the position starts again */
        audio_stream_open(dsp_rate, dsp_channels);
        dsp_consumed_base = audio_stream_consumed(); dsp_written = 0; dsp_told_written = ~0U;
        return 0;
    case 0x5001:   /* SYNC: until everything written has played */
        if (!audio_stream_queued()) return 0;
        linux_io_deadline = linux_task_deadline(10);
        return LINUX_IO_BLOCK;
    case 0x5008: case 0x5010: return 0;   /* POST, SETTRIGGER: output always runs */
    case 0x5012: {   /* GETOPTR: bytes played, fragments, position in the ring */
        unsigned int frame = (dsp_format == DSP_U8 ? 1 : dsp_format == DSP_S16 ? 2 : 4) * dsp_wav_channels;
        unsigned int bytes = (audio_stream_consumed() - dsp_consumed_base) * frame;
        unsigned int info[3] = {bytes, 0, bytes % dsp_buffer_bytes};
        memcpy((void *)(uintptr_t)argument, info, 12);
        return 0;
    }
    case 0x5002:   /* SPEED */
        if (value < 4000) value = 4000;
        if (value > 96000) value = 96000;
        dsp_rate = value; audio_stream_open(dsp_rate, dsp_channels);
        break;
    case 0x5003: value = value ? 2 : 1;   /* STEREO */
        /* fall through */
    case 0x5006:   /* CHANNELS */
        if (value < 1) value = 1;
        if (value > 2) value = 2;
        dsp_channels = dsp_wav_channels = value; audio_stream_open(dsp_rate, dsp_channels);
        if ((request & 0xffff) == 0x5003) value -= 1;
        break;
    case 0x5005:   /* SETFMT: U8 8, S16_LE 0x10, S32_LE 0x1000; others become S16_LE */
        dsp_format = value == 8 ? DSP_U8 : value == 0x1000 ? DSP_S32 : DSP_S16;
        value = dsp_format == DSP_U8 ? 8 : dsp_format == DSP_S32 ? 0x1000 : 0x10;
        break;
    case 0x500b: value = 0x10 | 8; break;   /* GETFMTS: S16_LE, U8 (S32 by SETFMT only) */
    case 0x5004: value = 4096; break;                /* GETBLKSIZE */
    case 0x500a: {   /* SETFRAGMENT: 2^size bytes x count */
        unsigned int size = value & 0xffff, count = value >> 16;
        if (size < 4 || size > 20 || count < 2) return -LINUX_EINVAL;
        dsp_buffer_bytes = (1U << size) * count; dsp_fragment_bytes = 1U << size;
        break;
    }
    case 0x500f: value = 0x1000; break;              /* GETCAPS: DSP_CAP_TRIGGER */
    case 0x500c: {   /* GETOSPACE: fragments, fragstotal, fragsize, bytes */
        unsigned int space = audio_stream_space() * 2 * dsp_channels;
        unsigned int info[4] = {space / 4096, 16384U * 2 * dsp_channels / 4096, 4096, space};
        memcpy((void *)(uintptr_t)argument, info, 16);
        return 0;
    }
    case 0x5017: value = audio_stream_queued() * 2 * dsp_channels; break;   /* GETODELAY */
    default: return -ENOTTY;
    }
    if (out) memcpy((void *)(uintptr_t)argument, &value, 4);
    return 0;
}
/* /dev/fb0's ioctls: the mode is the one Barnix booted with. */
static int framebuffer_ioctl(unsigned int request, unsigned int argument)
{
    unsigned int physical, width, height, pitch, bits, shifts[3];
    if (linux_screen(&physical, &width, &height, &pitch, &bits, shifts)) return -19;
    if (request == 0x4600 || request == 0x4601) {   /* FBIOGET_VSCREENINFO, FBIOPUT_VSCREENINFO (kept) */
        unsigned int var[40];
        memset(var, 0, sizeof(var));
        var[0] = var[2] = width; var[1] = var[3] = height; var[6] = bits;
        var[8] = shifts[0]; var[9] = 8; var[11] = shifts[1]; var[12] = 8; var[14] = shifts[2]; var[15] = 8;
        var[22] = var[23] = 0xffffffffU;   /* size in mm: unknown */
        var[25] = 10000;                   /* pixclock (ps): 100 MHz, about 60 Hz */
        if (!linux_user_range(argument, sizeof(var))) return -EFAULT;
        memcpy((void *)(uintptr_t)argument, var, sizeof(var));
        return 0;
    }
    if (request == 0x4602) {   /* FBIOGET_FSCREENINFO */
        unsigned char fix[68];
        memset(fix, 0, sizeof(fix));
        memcpy(fix, "Barnix FB", 9);
        unsigned int length = pitch * height, visual = 2;   /* FB_VISUAL_TRUECOLOR */
        memcpy(fix + 16, &physical, 4); memcpy(fix + 20, &length, 4); memcpy(fix + 32, &visual, 4);
        memcpy(fix + 44, &pitch, 4);
        if (!linux_user_range(argument, sizeof(fix))) return -EFAULT;
        memcpy((void *)(uintptr_t)argument, fix, sizeof(fix));
        return 0;
    }
    if (request == 0x460f) {   /* FBIOGET_CON2FBMAP: every console is fb0 */
        if (!linux_user_range(argument, 8)) return -EFAULT;
        ((unsigned int *)(uintptr_t)argument)[1] = 0;
        return 0;
    }
    if (request == 0x4606 || request == 0x4611 || request == 0x4605) return 0;   /* PAN_DISPLAY, BLANK, PUTCMAP */
    return -ENOTTY;
}
static int virtual_text(const OpenFile *file, const char **text);
/* An open file's size (lseek SEEK_END). */
static int file_size(OpenFile *file)
{
    const char *text;
    if (file->directory) return 0;
    if (file->device >= DEVICE_PASSWD) return virtual_text(file, &text);
    int size = file->handled ? fs_handle_size(&file->handle) : -1;
    return size >= 0 ? size : fs_file_size(file->name);
}
/* A socket's calls: IPv4 ones go to linux_net.c, local ones to linux_unix.c. */
static int sock_send(OpenFile *f, const unsigned char *data, unsigned int count, int nonblocking,
                     unsigned int address, unsigned int length)
{ return f->local ? linux_unix_send(f->local - 1, data, count, nonblocking, address, length)
                  : linux_net_send(f->socket - 1, data, count, nonblocking, address, length); }
static int sock_receive(OpenFile *f, unsigned char *data, unsigned int count, int nonblocking, int peek,
                        unsigned int address, unsigned int length_address)
{ return f->local ? linux_unix_receive(f->local - 1, data, count, nonblocking, peek, address, length_address)
                  : linux_net_receive(f->socket - 1, data, count, nonblocking, peek, address, length_address); }
static int sock_bind(OpenFile *f, unsigned int address, unsigned int length)
{ return f->local ? linux_unix_bind(f->local - 1, address, length) : linux_net_bind(f->socket - 1, address, length); }
static int sock_connect(OpenFile *f, unsigned int address, unsigned int length, int nonblocking)
{ return f->local ? linux_unix_connect(f->local - 1, address, length, nonblocking)
                  : linux_net_connect(f->socket - 1, address, length, nonblocking); }
static int sock_option(OpenFile *f, unsigned int level, unsigned int name, unsigned int value,
                       unsigned int length_address, int get)
{ return f->local ? linux_unix_option(f->local - 1, level, name, value, length_address, get)
                  : linux_net_option(f->socket - 1, level, name, value, length_address, get); }
static int sock_name(OpenFile *f, int peer, unsigned int address, unsigned int length_address)
{ return f->local ? linux_unix_name(f->local - 1, peer, address, length_address)
                  : linux_net_name(f->socket - 1, peer, address, length_address); }
static int sock_shutdown(OpenFile *f, unsigned int how)
{ return f->local ? linux_unix_shutdown(f->local - 1, how) : linux_net_shutdown(f->socket - 1, how); }
/* Text the kernel makes for a file (accounts, /proc): its size, -ENOENT
 * when the /proc entry went away (the process ended). */
static int virtual_text(const OpenFile *file, const char **text)
{
    if (file->device == DEVICE_PROC) return linux_proc_read(file->name, text);
    *text = account_text(file->device);
    return (int)strlen(*text);
}
static int transfer(unsigned int fd, unsigned int address, unsigned int count, int writing)
{
    OpenFile *file = get_file(fd);
    if (!file || (writing ? (file->flags & O_ACCMODE) == 0 :
                            (file->flags & O_ACCMODE) == O_WRONLY)) return -LINUX_EBADF;
    if (file->directory) return -EISDIR;
    if (file->pipe) return pipe_transfer(fd, address, count, writing, 0);
    if (!count) return 0;
    if (!linux_user_range(address, count)) return -EFAULT;
    unsigned char *data = (unsigned char *)(uintptr_t)address;
    if (file->device >= DEVICE_PASSWD) {
        if (writing) return -LINUX_EBADF;
        const char *text;
        int length = virtual_text(file, &text);
        if (length < 0) return -3;   /* ESRCH, as Linux for a process that ended */
        unsigned int size = (unsigned int)length;
        if (file->position >= size) return 0;
        unsigned int n = size - file->position < count ? size - file->position : count;
        memcpy(data, text + file->position, n);
        file->position += n;
        return (int)n;
    }
    if (file->device) {
        if (writing) return (int)count;
        if (file->device == DEVICE_NULL) return 0;
        if (file->device == DEVICE_ZERO) memset(data, 0, (int)count);
        else net_random(data, count);
        return (int)count;
    }
    if (file->hardware == HARDWARE_DSP)
        return writing ? dsp_write(data, count, (file->flags & O_NONBLOCK) != 0) : 0;
    if (file->hardware >= HARDWARE_INPUT)
        return writing ? (int)count : linux_input_read((unsigned int)file->hardware - HARDWARE_INPUT, data, count,
                                                       (file->flags & O_NONBLOCK) != 0);
    if (file->hardware == HARDWARE_FB) {   /* bytes of the frame at the position */
        unsigned int physical, width, height, pitch, bits, shifts[3];
        linux_screen(&physical, &width, &height, &pitch, &bits, shifts);
        unsigned int size = pitch * height;
        if (file->position >= size) return writing ? -28 : 0;   /* ENOSPC */
        unsigned int n = size - file->position < count ? size - file->position : count;
        if (writing) memcpy((void *)(uintptr_t)(physical + file->position), data, n);
        else memcpy(data, (const void *)(uintptr_t)(physical + file->position), n);
        file->position += n;
        return (int)n;
    }
    if (file->terminal)
        return writing ? linux_tty_write(data, count) : linux_tty_read(data, count, (file->flags & O_NONBLOCK) != 0);
    if (file->socket || file->local)
        return writing ? sock_send(file, data, count, (file->flags & O_NONBLOCK) != 0, 0, 0)
                       : sock_receive(file, data, count, (file->flags & O_NONBLOCK) != 0, 0, 0, 0);
    if (file->event) {   /* eventfd: 8-byte counter */
        if (count < 8) return -LINUX_EINVAL;
        unsigned long long value;
        if (writing) {
            memcpy(&value, data, 8);
            if (value == ~0ULL) return -LINUX_EINVAL;
            file->counter += value;
            linux_io_event();
            return 8;
        }
        if (!file->counter) {
            if (file->flags & O_NONBLOCK) return -EAGAIN;
            linux_io_deadline = 0;
            return LINUX_IO_BLOCK;
        }
        value = file->semaphore ? 1 : file->counter;
        file->counter -= value;
        memcpy(data, &value, 8);
        linux_io_event();
        return 8;
    }
    if (!writing) {
        int got = file->handled ? fs_read_handle(&file->handle, file->position, data, count) : -1;
        if (got < 0) got = fs_read(file->name, file->position, data, count);
        if (got < 0) return -EIO;
        file->position += got;
        return got;
    }
    int end=fs_pwrite(file->name,file->position,data,count,file->flags & O_APPEND);
    if(end<0)return end;
    file->position=end;
    return count;
}
/* Socket system calls (i386 numbers 359..373, sendmmsg, recvmmsg). */
static OpenFile *socket_file(unsigned int fd, int *error)
{
    OpenFile *file = get_file(fd);
    *error = !file ? -LINUX_EBADF : !file->socket && !file->local ? -88 : 0;   /* ENOTSOCK */
    return *error ? 0 : file;
}
/* msghdr (i386): name, namelen, iov, iovlen, control, controllen, flags. */
static int message_io(OpenFile *file, unsigned int header, unsigned int flags, int sending)
{
    if (!linux_user_range(header, 28)) return -EFAULT;
    unsigned int m[7];
    memcpy(m, (const void *)(uintptr_t)header, 28);
    if (m[3] > IOV_MAX || (m[3] && !linux_user_range(m[2], m[3] * 8))) return -EFAULT;
    static unsigned char bounce[65536];
    unsigned int total = 0;
    const unsigned int *iov = (const unsigned int *)(uintptr_t)m[2];
    int nonblocking = (file->flags & O_NONBLOCK) || (flags & 0x40);
    if (sending) {
        for (unsigned int i = 0; i < m[3]; i++) {
            unsigned int n = iov[i * 2 + 1] < sizeof(bounce) - total ? iov[i * 2 + 1] : sizeof(bounce) - total;
            if (n && !linux_user_range(iov[i * 2], n)) return -EFAULT;
            memcpy(bounce + total, (const void *)(uintptr_t)iov[i * 2], (int)n);
            total += n;
        }
        return sock_send(file, bounce, total, nonblocking, m[0], m[1]);
    }
    for (unsigned int i = 0; i < m[3]; i++) total += iov[i * 2 + 1];
    if (total > sizeof(bounce)) total = sizeof(bounce);
    unsigned int length_address = header + 4;   /* namelen, updated in place */
    int got = sock_receive(file, bounce, total, nonblocking, (flags & 2) != 0,
                                m[0], m[0] ? length_address : 0);
    if (got < 0) return got;
    unsigned int at = 0;
    for (unsigned int i = 0; i < m[3] && at < (unsigned int)got; i++) {
        unsigned int n = iov[i * 2 + 1] < (unsigned int)got - at ? iov[i * 2 + 1] : (unsigned int)got - at;
        if (n && !linux_user_range(iov[i * 2], n)) return -EFAULT;
        memcpy((void *)(uintptr_t)iov[i * 2], bounce + at, (int)n);
        at += n;
    }
    unsigned int zero = 0;
    memcpy((void *)(uintptr_t)(header + 20), &zero, 4);   /* no control data */
    memcpy((void *)(uintptr_t)(header + 24), &zero, 4);
    return got;
}
/* A descriptor for a new socket (flags: SOCK_NONBLOCK, SOCK_CLOEXEC). */
static int socket_descriptor(int index, int local, unsigned int flags)
{
    int fd = free_fd(0);
    if (fd < 0) return fd;
    OpenFile *slot = 0;
    for (int i = 0; i < FILE_COUNT; i++) if (!descriptions[i].refs) { slot = &descriptions[i]; break; }
    if (!slot) return -ENFILE;
    memset(slot, 0, sizeof(*slot));
    slot->refs = 1;
    if (local) slot->local = index + 1; else slot->socket = index + 1;
    slot->flags = O_RDWR | (flags & O_NONBLOCK);
    strcpy(slot->name, "socket:[1]");
    files[fd] = slot; descriptor_flags[fd] = flags & O_CLOEXEC ? 1 : 0;
    return fd;
}
static int socket_call(unsigned int number, const unsigned int *args)
{
    int error;
    OpenFile *file;
    switch (number) {
    case 359: {   /* socket(family, type, protocol) */
        int local = args[0] == 1;   /* AF_UNIX */
        int index = local ? linux_unix_socket(args[1]) : linux_net_socket(args[0], args[1], args[2]);
        if (index < 0) return index;
        int fd = socket_descriptor(index, local, args[1]);
        if (fd < 0) { if (local) linux_unix_close(index); else linux_net_close(index); }
        return fd;
    }
    case 360: {   /* socketpair(AF_UNIX, type, protocol, fds) */
        if (args[0] != 1) return -95;   /* EOPNOTSUPP */
        if (!linux_user_range(args[3], 8)) return -EFAULT;
        int ends[2];
        error = linux_unix_pair(args[1], ends);
        if (error) return error;
        int fds[2];
        fds[0] = socket_descriptor(ends[0], 1, args[1]);
        fds[1] = fds[0] < 0 ? fds[0] : socket_descriptor(ends[1], 1, args[1]);
        if (fds[1] < 0) {
            if (fds[0] >= 0) close_fd((unsigned int)fds[0]); else linux_unix_close(ends[0]);
            linux_unix_close(ends[1]);
            return fds[1];
        }
        memcpy((void *)(uintptr_t)args[3], fds, 8);
        return 0;
    }
    case 363:   /* listen */
        if (!(file = socket_file(args[0], &error))) return error;
        return file->local ? linux_unix_listen(file->local - 1, args[1]) : -95;
    case 364: {   /* accept4(fd, address, length, flags) */
        if (!(file = socket_file(args[0], &error))) return error;
        if (!file->local) return -95;   /* no IPv4 servers yet */
        if (args[3] & ~(O_NONBLOCK | O_CLOEXEC)) return -LINUX_EINVAL;
        int index = linux_unix_accept(file->local - 1, (file->flags & O_NONBLOCK) != 0, args[1], args[2]);
        if (index < 0) return index;
        int fd = socket_descriptor(index, 1, args[3]);
        if (fd < 0) linux_unix_close(index);
        return fd;
    }
    case 361: if (!(file = socket_file(args[0], &error))) return error; return sock_bind(file, args[1], args[2]);
    case 362: if (!(file = socket_file(args[0], &error))) return error;
        return sock_connect(file, args[1], args[2], (file->flags & O_NONBLOCK) != 0);
    case 365: case 366: if (!(file = socket_file(args[0], &error))) return error;
        return sock_option(file, args[1], args[2], args[3], args[4], number == 365);
    case 367: case 368: if (!(file = socket_file(args[0], &error))) return error;
        return sock_name(file, number == 368, args[1], args[2]);
    case 369: {   /* sendto(fd, buffer, length, flags, address, address length) */
        if (!(file = socket_file(args[0], &error))) return error;
        if (args[2] && !linux_user_range(args[1], args[2])) return -EFAULT;
        return sock_send(file, (const unsigned char *)(uintptr_t)args[1], args[2],
                              (file->flags & O_NONBLOCK) || (args[3] & 0x40), args[4], args[5]);
    }
    case 371: {   /* recvfrom(fd, buffer, length, flags, address, address length) */
        if (!(file = socket_file(args[0], &error))) return error;
        if (args[2] && !linux_user_range(args[1], args[2])) return -EFAULT;
        return sock_receive(file, (unsigned char *)(uintptr_t)args[1], args[2],
                                 (file->flags & O_NONBLOCK) || (args[3] & 0x40), (args[3] & 2) != 0, args[4], args[5]);
    }
    case 370: case 372: if (!(file = socket_file(args[0], &error))) return error;
        return message_io(file, args[1], args[2], number == 370);
    case 345: case 337: {   /* sendmmsg, recvmmsg(fd, vector, count, flags): mmsghdr is msghdr + length */
        if (!(file = socket_file(args[0], &error))) return error;
        unsigned int done = 0;
        for (; done < args[2] && done < 64; done++) {
            unsigned int entry = args[1] + done * 32;
            int n = message_io(file, entry, args[3] | (done ? 0x40U : 0U), number == 345);
            if (n < 0) return done ? (int)done : n;
            unsigned int length = (unsigned int)n;
            memcpy((void *)(uintptr_t)(entry + 28), &length, 4);
        }
        return (int)done;
    }
    case 373: if (!(file = socket_file(args[0], &error))) return error; return sock_shutdown(file, args[1]);
    }
    return -LINUX_ENOSYS;
}
static unsigned int file_ready(unsigned int fd);
/* Entries of an epoll instance that are ready, written to out (12-byte
 * i386 epoll_event) up to capacity; out 0 just counts. */
static int epoll_collect(unsigned int index, unsigned char *out, unsigned int capacity)
{
    Epoll *e = &state->epolls[index];
    unsigned int previous = file_task, found = 0;
    file_task = e->table;   /* its descriptors, whoever waits */
    for (unsigned int i = 0; i < e->count && found < capacity; i++) {
        if (e->items[i].off) continue;
        if (!get_file((unsigned int)e->items[i].fd)) {   /* closed: Linux forgets it */
            e->items[i--] = e->items[--e->count];
            continue;
        }
        unsigned int bits = file_ready((unsigned int)e->items[i].fd);
        unsigned int got = bits & (e->items[i].events | 8U | 16U) & 0x3fU;
        if ((e->items[i].events & 0x2000U) && (bits & 16U)) got |= 0x2000U;   /* EPOLLRDHUP */
        if (!got) continue;
        if (out) {
            memcpy(out + found * 12, &got, 4);
            memcpy(out + found * 12 + 4, &e->items[i].data, 8);
            if (e->items[i].events & (1U << 30)) e->items[i].off = 1;   /* EPOLLONESHOT */
        }
        found++;
    }
    file_task = previous;
    return (int)found;
}
static int epoll_ready(unsigned int index) { return epoll_collect(index, 0, EPOLL_ITEMS) > 0; }
static int epoll_create(unsigned int flags)
{
    if (flags & ~O_CLOEXEC) return -LINUX_EINVAL;
    unsigned int index = 0;
    while (index < EPOLLS && state->epolls[index].used) index++;
    if (index == EPOLLS) return -ENFILE;
    int fd = free_fd(0);
    if (fd < 0) return fd;
    OpenFile *slot = 0;
    for (int i = 0; i < FILE_COUNT; i++) if (!descriptions[i].refs) { slot = &descriptions[i]; break; }
    if (!slot) return -ENFILE;
    memset(&state->epolls[index], 0, sizeof(Epoll));
    state->epolls[index].used = 1; state->epolls[index].table = file_task;
    memset(slot, 0, sizeof(*slot));
    slot->refs = 1; slot->epoll = (int)index + 1; slot->flags = O_RDWR;
    strcpy(slot->name, "anon_inode:[eventpoll]");
    files[fd] = slot; descriptor_flags[fd] = flags & O_CLOEXEC ? 1 : 0;
    return fd;
}
static int epoll_control(unsigned int epfd, unsigned int op, unsigned int fd, unsigned int event)
{
    OpenFile *file = get_file(epfd);
    if (!file) return -LINUX_EBADF;
    if (!file->epoll || epfd == fd) return -LINUX_EINVAL;
    if (!get_file(fd)) return -LINUX_EBADF;
    if (get_file(fd)->directory || (!get_file(fd)->pipe && !get_file(fd)->socket && !get_file(fd)->local &&
        !get_file(fd)->terminal && !get_file(fd)->event && !get_file(fd)->epoll && !get_file(fd)->device &&
        !get_file(fd)->hardware))
        return -1;   /* EPERM: regular files are always ready, Linux refuses them */
    Epoll *e = &state->epolls[file->epoll - 1];
    unsigned int at = 0;
    while (at < e->count && e->items[at].fd != (int)fd) at++;
    if (op == 2) {   /* EPOLL_CTL_DEL */
        if (at == e->count) return -ENOENT;
        e->items[at] = e->items[--e->count];
        return 0;
    }
    if (op != 1 && op != 3) return -LINUX_EINVAL;
    if (!linux_user_range(event, 12)) return -EFAULT;
    if (op == 1 && at < e->count) return -17;   /* EEXIST */
    if (op == 3 && at == e->count) return -ENOENT;
    if (op == 1) { if (e->count == EPOLL_ITEMS) return -28; e->count++; }   /* ENOSPC */
    e->items[at].fd = (int)fd; e->items[at].off = 0;
    memcpy(&e->items[at].events, (const void *)(uintptr_t)event, 4);
    memcpy(&e->items[at].data, (const void *)(uintptr_t)(event + 4), 8);
    return 0;
}
static int epoll_wait(unsigned int epfd, unsigned int events, unsigned int maximum, unsigned int deadline,
                      int immediate, int forever)
{
    OpenFile *file = get_file(epfd);
    if (!file) return -LINUX_EBADF;
    if (!file->epoll || !maximum || maximum > 0x7fffffffU / 12) return -LINUX_EINVAL;
    if (!linux_user_range(events, maximum * 12)) return -EFAULT;
    int found = epoll_collect(file->epoll - 1, (unsigned char *)(uintptr_t)events, maximum);
    if (found || immediate) return found;
    if (linux_signal_pending()) return -4;
    if (!forever && (!deadline || linux_task_expired(deadline))) return 0;
    linux_io_deadline = forever ? 0 : deadline;
    return LINUX_IO_BLOCK;
}
/* What fd is ready for (poll bits: IN 1, OUT 4, ERR 8, HUP 16, NVAL 32). */
static unsigned int file_ready(unsigned int fd)
{
    OpenFile *file = get_file(fd);
    if (!file) return 32;
    if (file->terminal) return (linux_tty_readable() ? 1U : 0U) | 4U;
    if (file->event) return (file->counter ? 1U : 0U) | 4U;
    if (file->socket) return linux_net_ready(file->socket - 1);
    if (file->local) return linux_unix_ready(file->local - 1);
    if (file->epoll) return epoll_ready(file->epoll - 1) ? 1U : 0U;
    if (file->hardware == HARDWARE_DSP) return dsp_writable() ? 4U : 0U;
    if (file->hardware >= HARDWARE_INPUT) return linux_input_ready((unsigned int)file->hardware - HARDWARE_INPUT);
    if (file->hardware) return 5;
    if (file->pipe) {
        Pipe *pipe = file->pipe;
        if (file->flags & O_ACCMODE) return pipe->readers ? (PIPE_SIZE - pipe->used ? 4U : 0U) : 8U;
        return (pipe->used ? 1U : 0U) | (pipe->writers ? 0U : 17U);
    }
    return 5U;   /* files and devices never wait */
}
/* poll: ready count, or wait (forever, or until deadline) for an event. */
static int poll_files(unsigned int address, unsigned int count, unsigned int deadline, int immediate, int forever)
{
    if (count > 1024) return -LINUX_EINVAL;
    if (count && !linux_user_range(address, count * 8)) return -EFAULT;
    unsigned char *fds = (unsigned char *)(uintptr_t)address;
    int ready = 0;
    for (unsigned int i = 0; i < count; i++) {
        int fd; unsigned short events, revents = 0;
        memcpy(&fd, fds + i * 8, 4); memcpy(&events, fds + i * 8 + 4, 2);
        if (fd >= 0) {
            unsigned int state_bits = file_ready((unsigned int)fd);
            revents = (unsigned short)(state_bits & ((events & 0x307U) | 56U));   /* IN/PRI/OUT/RDNORM.., ERR, HUP, NVAL */
            if ((events & 0x40U) && (state_bits & 1)) revents |= 0x40;   /* POLLRDNORM */
            if ((events & 0x100U) && (state_bits & 4)) revents |= 0x100;  /* POLLWRNORM */
        }
        memcpy(fds + i * 8 + 6, &revents, 2);
        if (revents) ready++;
    }
    if (ready || immediate) return ready;
    if (linux_signal_pending()) return -4;
    if (!forever && linux_task_expired(deadline)) return 0;
    if (!forever && !deadline) return 0;   /* no timer to wait with */
    linux_io_deadline = forever ? 0 : deadline;
    return LINUX_IO_BLOCK;
}
static int select_files(unsigned int count, unsigned int reads, unsigned int writes, unsigned int errors,
                        unsigned int deadline, int immediate, int forever)
{
    if (count > 1024) return -LINUX_EINVAL;
    unsigned int bytes = (count + 31) / 32 * 4;
    unsigned int sets[3] = {reads, writes, errors}, want[3][FD_COUNT / 32] = {{0}}, got[3][FD_COUNT / 32] = {{0}};
    for (int k = 0; k < 3; k++) {
        if (!sets[k] || !bytes) continue;
        if (!linux_user_range(sets[k], bytes)) return -EFAULT;
        memcpy(want[k], (const void *)(uintptr_t)sets[k], bytes < sizeof(want[k]) ? bytes : sizeof(want[k]));
    }
    int ready = 0;
    for (unsigned int fd = 0; fd < count && fd < FD_COUNT; fd++) {
        unsigned int bit = 1U << (fd & 31), word = fd / 32;
        if (!((want[0][word] | want[1][word] | want[2][word]) & bit)) continue;
        unsigned int state_bits = file_ready(fd);
        if (state_bits & 32) return -LINUX_EBADF;
        if ((want[0][word] & bit) && (state_bits & 17)) { got[0][word] |= bit; ready++; }
        if ((want[1][word] & bit) && (state_bits & 12)) { got[1][word] |= bit; ready++; }
    }
    if (!ready && !immediate) {
        if (linux_signal_pending()) return -4;
        if (forever || (deadline && !linux_task_expired(deadline))) {
            linux_io_deadline = forever ? 0 : deadline;
            return LINUX_IO_BLOCK;
        }
    }
    for (int k = 0; k < 3; k++) {
        if (!sets[k] || !bytes) continue;
        memset((void *)(uintptr_t)sets[k], 0, (int)bytes);
        memcpy((void *)(uintptr_t)sets[k], got[k], bytes < sizeof(got[k]) ? bytes : sizeof(got[k]));
    }
    return ready;
}
/* mmap2: anonymous memory appears when touched; a file's bytes are read in
 * now (a private copy: writes to MAP_SHARED files are not written back). */
static int map_memory(unsigned int address, unsigned int length, unsigned int prot,
                      unsigned int flags, unsigned int fd, unsigned int page_offset)
{
    enum { SHARED = 1, PRIVATE = 2, ANONYMOUS = 0x20 };
    if (!(flags & (SHARED | PRIVATE)) || (prot & ~7U) || !length) return -LINUX_EINVAL;
    OpenFile *file = 0;
    if (!(flags & ANONYMOUS)) {
        file = get_file(fd);
        if (!file) return -LINUX_EBADF;
        if (file->device == DEVICE_ZERO) file = 0;   /* /dev/zero: anonymous memory */
        else if (file->hardware == HARDWARE_FB) {   /* the screen itself */
            unsigned int physical, width, height, pitch, bits, shifts[3];
            if (linux_screen(&physical, &width, &height, &pitch, &bits, shifts)) return -19;
            unsigned int size = (pitch * height + 4095U) & ~4095U;
            if (page_offset * 4096U >= size || length > size - page_offset * 4096U) return -LINUX_EINVAL;
            int mapped = linux_memory_map(address, length, prot, flags, 0);
            if ((unsigned int)mapped >= 0xfffff000U) return mapped;
            if (linux_memory_device((unsigned int)mapped, (length + 4095U) & ~4095U, physical + page_offset * 4096U, prot)) {
                linux_memory_unmap((unsigned int)mapped, length);
                return -12;
            }
            console_hold(1);   /* the program draws the screen now */
            return mapped;
        }
        else if (file->directory || file->terminal || file->pipe || file->device ||
                 (file->flags & O_ACCMODE) == O_WRONLY) return -19;   /* ENODEV */
        if (page_offset > 0xfffffU) return -LINUX_EINVAL;
    }
    int mapped = linux_memory_map(address, length, file ? prot | 3U : prot, flags, 0);
    if ((unsigned int)mapped >= 0xfffff000U) return mapped;
    if (file) {
        if (!linux_user_range((unsigned int)mapped, length)) { linux_memory_unmap((unsigned int)mapped, length); return -12; }
        int got = file->handled ? fs_read_handle(&file->handle, page_offset * 4096U, (void *)(uintptr_t)(unsigned int)mapped, length) : -1;
        if (got < 0) got = fs_read(file->name, page_offset * 4096U, (void *)(uintptr_t)(unsigned int)mapped, length);
        if (got < 0 && fs_file_size(file->name) > (int)(page_offset * 4096U)) {
            linux_memory_unmap((unsigned int)mapped, length);
            return -EIO;
        }
        if (prot != 3U) linux_memory_protect((unsigned int)mapped, (length + 4095U) & ~4095U, prot);
    }
    return mapped;
}
/* RLIMIT_NOFILE 7, RLIMIT_STACK 3, RLIMIT_NPROC 6; the rest unlimited. */
static void resource_limit(unsigned int resource, unsigned long long *soft, unsigned long long *hard)
{
    *soft = *hard = ~0ULL;
    if (resource == 7) *soft = *hard = FD_COUNT;
    else if (resource == 3) *soft = LINUX_STACK_SIZE;
    else if (resource == 6) *soft = *hard = LINUX_TASK_LIMIT;
}
int linux_syscall_dispatch(LinuxSyscallFrame *frame)
{
    if (!frame) return -LINUX_EINVAL;
    unsigned int a = frame->ebx, b = frame->ecx, c = frame->edx;
    switch (frame->eax) {
    case LINUX_SYS_execve: return linux_execve(a, b, c);
    case LINUX_SYS_brk: return linux_memory_brk(a);
    case 125: return linux_memory_protect(a, b, c); /* mprotect */
    case 90: {   /* old mmap: the six arguments in memory, offset in bytes */
        if (!linux_user_range(a, 24)) return -EFAULT;
        unsigned int args[6];
        memcpy(args, (const void *)(uintptr_t)a, sizeof(args));
        if (args[5] & 4095U) return -LINUX_EINVAL;
        return map_memory(args[0], args[1], args[2], args[3], args[4], args[5] >> 12);
    }
    case __NR_mmap2: return map_memory(a, b, c, frame->esi, frame->edi, frame->ebp);
    case __NR_munmap: return linux_memory_unmap(a, b);
    case 163: return linux_memory_remap(a, b, c, frame->esi, frame->edi);   /* mremap */
    case 144: case 150: case 151: case 152: case 153: case 219:
        return 0;   /* msync, mlock, munlock, mlockall, munlockall, madvise: nothing to do */
    case __NR_clock_gettime:
    case 403: { /* clock_gettime64: i386 uses two 64-bit fields. */
        if (a > 11 || !linux_user_range(b, frame->eax == 403 ? 16 : 8)) return -LINUX_EINVAL;
        unsigned int tick = clock_ms();
        unsigned int sec = tick / 1000, nsec = tick % 1000 * 1000000U;
        if (a == 0 || a == 5 || a == 8) {   /* REALTIME (_COARSE, _ALARM): the date */
            unsigned int ms;
            realtime(tick, &sec, &ms);
            nsec = ms * 1000000U;
        }
        if (frame->eax == 403) {
            unsigned int result[4] = {sec, 0, nsec, 0};
            memcpy((void *)(uintptr_t)b, result, sizeof(result));
        } else {
            unsigned int result[2] = {sec, nsec};
            memcpy((void *)(uintptr_t)b, result, sizeof(result));
        }
        return 0;
    }
    case __NR_gettimeofday: {
        if (a) {
            if (!linux_user_range(a, 8)) return -EFAULT;
            unsigned int sec, ms;
            realtime(clock_ms(), &sec, &ms);
            unsigned int result[2] = {sec, ms * 1000U};
            memcpy((void *)(uintptr_t)a, result, sizeof(result));
        }
        if (b) { if (!linux_user_range(b, 8)) return -EFAULT; memset((void *)(uintptr_t)b, 0, 8); }
        return 0;
    }
    case __NR_rt_sigaction: return linux_signal_action(a, b, c, frame->esi);
    case __NR_rt_sigprocmask: return linux_signal_mask(a, b, c, frame->esi);
    case __NR_set_thread_area: return linux_tss_set_thread_area(a);
    case LINUX_SYS_getuid:
    case LINUX_SYS_geteuid:
    case LINUX_SYS_getgid: /* getgid */
    case LINUX_SYS_getegid: /* getegid */
    case LINUX_SYS_getuid32: case LINUX_SYS_getgid32:
    case LINUX_SYS_geteuid32: case LINUX_SYS_getegid32: /* 32-bit IDs */
        return permissions_uid();
    case LINUX_SYS_read: return transfer(a, b, c, 0);
    case LINUX_SYS_write: return transfer(a, b, c, 1);
    case __NR_pipe: return create_pipe(a, 0);
    case __NR_pipe2: return create_pipe(a, b);
    case LINUX_SYS_close: return close_fd(a);
    case 60: { /* umask */
        unsigned int old = task_umask[file_task];
        task_umask[file_task] = a & 0777U;
        return old;
    }
    case 15: { /* chmod */
        char path[PATH_SIZE]; int error = copy_path(path, a);
        return error ? error : fs_chmod(path, b) ? -EACCES : 0;
    }
    case 94: { /* fchmod */
        OpenFile *file = get_file(a);
        if (!file) return -LINUX_EBADF;
        if (file->terminal || file->pipe) return -LINUX_EINVAL;
        return fs_chmod(file->name, b) ? -EACCES : 0;
    }
    case 306: { /* fchmodat */
        char path[PATH_SIZE]; int error = path_at(path, a, b, 0);
        return error ? error : fs_chmod(path, c) ? -EACCES : 0;
    }
    case 10:
    case 301: { /* unlink, unlinkat (AT_REMOVEDIR 0x200) */
        unsigned int dirfd = (unsigned int)-100, flags = 0;
        if (frame->eax == 301) { dirfd = a; a = b; flags = c; }
        if (flags & ~0x200U) return -LINUX_EINVAL;
        char path[PATH_SIZE]; int error = path_at(path, dirfd, a, 0);
        if (error) return error;
        if (flags) return fs_rmdir(path) ? -39 : 0;
        FsFileInfo info;
        if (fs_link_info(path, &info)) return linux_unix_bound(path, 1) ? 0 : -ENOENT;   /* a socket's name */
        if ((info.mode & 0xf000) == 0x4000) return -EISDIR;
        return fs_rm(path) ? -EACCES : 0;
    }
    case 9:
    case 303: { /* link, linkat(olddirfd, old, newdirfd, new, flags) */
        char old_path[PATH_SIZE], new_path[PATH_SIZE];
        int error = frame->eax == 9 ? path_at(old_path, (unsigned int)-100, a, 0) : path_at(old_path, a, b, 0);
        if (!error) error = frame->eax == 9 ? path_at(new_path, (unsigned int)-100, b, 0) : path_at(new_path, c, frame->esi, 0);
        if (error) return error;
        FsFileInfo info;
        if (fs_link_info(old_path, &info)) return -ENOENT;
        if ((info.mode & 0xf000) == 0x4000) return -1;   /* EPERM: folders have one name */
        if (!fs_link_info(new_path, &info)) return -17;  /* EEXIST */
        error = fs_link(old_path, new_path);
        return error == -13 ? -EACCES : error ? -EIO : 0;
    }
    case 38:
    case 302:
    case 353: { /* rename, renameat, renameat2 (flags 0) */
        char old_path[PATH_SIZE], new_path[PATH_SIZE];
        int error;
        if (frame->eax == 38) {
            error = path_at(old_path, (unsigned int)-100, a, 0);
            if (!error) error = path_at(new_path, (unsigned int)-100, b, 0);
        } else {
            if (frame->eax == 353 && frame->edi) return -LINUX_EINVAL;
            error = path_at(old_path, a, b, 0);
            if (!error) error = path_at(new_path, c, frame->esi, 0);
        }
        if (error) return error;
        FsFileInfo info;
        if (fs_link_info(old_path, &info)) return -ENOENT;
        if (!fs_link_info(new_path, &info) && (info.mode & 0xf000) != 0x4000) fs_rm(new_path);   /* replaced */
        return fs_mv(old_path, new_path) ? -EIO : 0;
    }
    case LINUX_SYS_open:
    case 295: { /* openat */
        unsigned int dirfd = (unsigned int)-100, create_mode = c;
        if (frame->eax == 295) { dirfd = a; a = b; b = c; create_mode = frame->esi; }
        char path[PATH_SIZE];
        int error = path_at(path, dirfd, a, 0);
        if (error) return error;
        return open_path(path, b, create_mode);
    }
    case LINUX_SYS_dup:
    case LINUX_SYS_dup2: {
        OpenFile *file = get_file(a);
        if (!file) return -LINUX_EBADF;
        int fd = frame->eax == LINUX_SYS_dup ? free_fd(0) : (b < FD_COUNT ? (int)b : -LINUX_EBADF);
        if (fd < 0) return fd;
        if ((unsigned int)fd == a) return fd;
        if (files[fd]) close_fd(fd);
        files[fd] = file; file->refs++; descriptor_flags[fd] = 0;
        return fd;
    }
    case LINUX_SYS_fcntl:
    case 221: { /* fcntl64 */
        OpenFile *file = get_file(a);
        if (!file) return -LINUX_EBADF;
        if (b == 0 || b == 1030) { /* F_DUPFD, F_DUPFD_CLOEXEC */
            if (c >= FD_COUNT) return -LINUX_EINVAL;
            int fd = free_fd(c);
            if (fd < 0) return fd;
            files[fd] = file; file->refs++; descriptor_flags[fd] = b == 1030; return fd;
        }
        if ((b >= 5 && b <= 7) || (b >= 12 && b <= 14) || (b >= 36 && b <= 38))
            return 0;   /* record locks: one user of every file */
        if (b == 1033 || b == 1034) return 0;   /* F_ADD_SEALS, F_GET_SEALS */
        if (b == 1) return descriptor_flags[a];
        if (b == 2) { descriptor_flags[a] = c & 1; return 0; }
        if (b == 3) return file->flags;
        if (b == 4) {
            if (file->terminal && (c & O_NONBLOCK)) return 0;   /* the console keeps blocking */
            file->flags = (file->flags & (O_ACCMODE | O_LARGEFILE | O_DIRECTORY)) | (c & (O_APPEND | O_NONBLOCK));
            return 0;
        }
        if (b == 1032 && file->pipe) return PIPE_SIZE; /* F_GETPIPE_SZ */
        return -LINUX_EINVAL;
    }
    case LINUX_SYS_lseek: {
        OpenFile *file = get_file(a);
        if (!file) return -LINUX_EBADF;
        if (file->terminal || file->pipe || file->event || file->socket || file->local) return -ESPIPE;
        if (c > 2) return -LINUX_EINVAL;
        if (file->device && file->device < DEVICE_PASSWD) return 0;   /* /dev/null and friends */
        int size = c == 2 ? file_size(file) : 0;
        if (size < 0) return -EIO;
        unsigned int base = c == 2 ? (unsigned int)size : c == 1 ? file->position : 0;
        long long position = (long long)base + (int)b;
        if (position < 0) return -LINUX_EINVAL;
        if (position > 0x7fffffff) return -75; /* EOVERFLOW */
        file->position = (unsigned int)position;
        return (int)position;
    }
    case 140: { /* _llseek: 64-bit result through a user pointer. */
        OpenFile *file = get_file(a);
        if (!file) return -LINUX_EBADF;
        if (file->terminal || file->pipe) return -ESPIPE;
        if (!linux_user_range(frame->esi, 8)) return -EFAULT;
        if (frame->edi > 2) return -LINUX_EINVAL;
        int size = frame->edi == 2 ? file_size(file) : 0;
        if (size < 0) return -EIO;
        long long offset = (long long)(int)b * 0x100000000LL + c;
        long long base = frame->edi == 2 ? (unsigned int)size : frame->edi == 1 ? file->position : 0U;
        long long position = base + offset;
        if (position < 0 || position > 0x7fffffffLL) return -LINUX_EINVAL;
        file->position = (unsigned int)position;
        unsigned long long result = (unsigned long long)position;
        memcpy((void *)(uintptr_t)frame->esi, &result, sizeof(result));
        return 0;
    }
    case LINUX_SYS_stat64:
    case LINUX_SYS_lstat64: {
        char path[PATH_SIZE];
        int error = path_at(path, (unsigned int)-100, a, 0);
        return error ? error : stat_path(path, b, frame->eax == LINUX_SYS_stat64);
    }
    case 300: { /* fstatat64: AT_SYMLINK_NOFOLLOW 0x100, AT_EMPTY_PATH 0x1000 */
        if (frame->esi & ~0x1900U) return -LINUX_EINVAL;
        if (!linux_user_range(b, 1)) return -EFAULT;
        if (!*(const char *)(uintptr_t)b && (frame->esi & 0x1000U)) {
            frame->eax = LINUX_SYS_fstat64; frame->ebx = a; frame->ecx = c;
            return linux_syscall_dispatch(frame);
        }
        char path[PATH_SIZE];
        int error = path_at(path, a, b, 0);
        return error ? error : stat_path(path, c, !(frame->esi & 0x100U));
    }
    case LINUX_SYS_fstat64: return stat_descriptor(a, b);
    case LINUX_SYS_getdents: {
        OpenFile *file = get_file(a);
        if (!file) return -LINUX_EBADF;
        if (!file->directory) return -20;
        if (!linux_user_range(b, c)) return -EFAULT;
        if (file->device == DEVICE_PROC) return proc_getdents(file, (unsigned char *)(uintptr_t)b, c, 0);
        return fs_getdents(file->name, (void *)(uintptr_t)b, c, &file->position);
    }
    case 220: { /* getdents64: the getdents records, widened (opendir in modern glibc) */
        OpenFile *file = get_file(a);
        if (!file) return -LINUX_EBADF;
        if (!file->directory) return -20;
        if (!linux_user_range(b, c)) return -EFAULT;
        if (file->device == DEVICE_PROC) return proc_getdents(file, (unsigned char *)(uintptr_t)b, c, 1);
        static unsigned char old[1024];
        unsigned int out = 0;
        for (;;) {
            unsigned int position = file->position;
            int n = fs_getdents(file->name, old, sizeof(old), &position);
            if (n < 0) return out ? (int)out : n;
            if (!n) return (int)out;
            for (int at = 0; at < n;) {
                unsigned char *r = old + at;
                unsigned int ino = r[0] | r[1] << 8 | r[2] << 16 | (unsigned int)r[3] << 24;
                unsigned int next = r[4] | r[5] << 8 | r[6] << 16 | (unsigned int)r[7] << 24;
                unsigned int length = r[8] | r[9] << 8, name = (unsigned int)strlen((const char *)r + 10);
                unsigned int need = (19 + name + 1 + 7) & ~7U;
                if (out + need > c) return out ? (int)out : -LINUX_EINVAL;
                unsigned char *d = (unsigned char *)(uintptr_t)b + out;
                memset(d, 0, (int)need);
                memcpy(d, &ino, 4); memcpy(d + 8, &next, 4);
                d[16] = (unsigned char)need; d[17] = (unsigned char)(need >> 8); d[18] = length ? r[length - 1] : 0;
                memcpy(d + 19, r + 10, (int)name);
                out += need; file->position = next;
                if (!length) break;
                at += (int)length;
            }
        }
    }
    case 311: return 0;              /* set_robust_list: no threads to clean up after */
    case 383: case 386: return -LINUX_ENOSYS;   /* statx, rseq: glibc falls back quietly */
    case 355: /* getrandom */
        if (!linux_user_range(a, b)) return -EFAULT;
        net_random((void *)(uintptr_t)a, b);
        return (int)b;
    case 39:
    case 296: { /* mkdir, mkdirat */
        unsigned int dirfd = (unsigned int)-100;
        if (frame->eax == 296) { dirfd = a; a = b; }
        char path[PATH_SIZE]; int error = path_at(path, dirfd, a, 0);
        if (error) return error;
        FsFileInfo info;
        if (!fs_link_info(path, &info)) return -17;   /* EEXIST */
        char parent[PATH_SIZE]; strcpy(parent, path);
        char *slash = 0;
        for (char *q = parent; *q; q++) if (*q == '/') slash = q;
        if (slash) { if (slash == parent) slash[1] = 0; else *slash = 0; if (!fs_is_dir(parent)) return -ENOENT; }
        if (fs_mkdir(path)) return -13;
        fs_chmod(path, ((frame->eax == 296 ? c : b) & 07777U) & ~task_umask[file_task]);   /* the mode asked (pulse checks 0700) */
        return 0;
    }
    case 40: { /* rmdir */
        char path[PATH_SIZE]; int error = copy_path(path, a);
        return error ? error : fs_rmdir(path) ? -39 : 0;   /* ENOTEMPTY (or missing) */
    }
    case 85:
    case 305: { /* readlink, readlinkat */
        unsigned int dirfd = (unsigned int)-100;
        if (frame->eax == 305) { dirfd = a; a = b; b = c; c = frame->esi; }
        char path[PATH_SIZE], target[PATH_SIZE];
        int error = path_at(path, dirfd, a, 0);
        if (error) return error;
        if (!c) return -LINUX_EINVAL;
        if (!linux_user_range(b, c)) return -EFAULT;
        if (!strcmp(path, "/sys/class/graphics/fb0/device/subsystem")) {   /* the X server: not a PCI card */
            static const char platform[] = "../../../../bus/platform";
            unsigned int n = sizeof(platform) - 1 < c ? sizeof(platform) - 1 : c;
            memcpy((void *)(uintptr_t)b, platform, n);
            return (int)n;
        }
        int own, kind = proc_path(path, 0, &own);
        if (kind < 0) return kind;
        if (kind) {
            if (kind != LINUX_PROC_LINK || linux_proc_link(path, target)) return -LINUX_EINVAL;
            unsigned int n = strlen(target);
            if (n > c) n = c;
            memcpy((void *)(uintptr_t)b, target, n);
            return (int)n;
        }
        int n = fs_readlink(path, target, sizeof(target));
        if (n < 0) return n == -1 ? -ENOENT : n;
        if ((unsigned int)n > c) n = (int)c;
        memcpy((void *)(uintptr_t)b, target, (unsigned int)n);
        return n;
    }
    case 83:
    case 304: { /* symlink, symlinkat */
        unsigned int dirfd = (unsigned int)-100;
        if (frame->eax == 304) { dirfd = b; b = c; }
        char target[PATH_SIZE], path[PATH_SIZE];
        int error = copy_path(target, a);
        if (!error) error = path_at(path, dirfd, b, 0);
        if (error) return error;
        FsFileInfo info;
        if (!fs_link_info(path, &info)) return -17;
        return fs_symlink(target, path) ? -EACCES : 0;
    }
    case 76:
    case 191: { /* getrlimit, ugetrlimit: the real limits (descriptors, stack, threads), others none */
        if (!linux_user_range(b, 8)) return -EFAULT;
        unsigned long long soft, hard;
        resource_limit(a, &soft, &hard);
        unsigned int pair[2] = {soft > 0xffffffffULL ? 0xffffffffU : (unsigned int)soft,
                                hard > 0xffffffffULL ? 0xffffffffU : (unsigned int)hard};
        memcpy((void *)(uintptr_t)b, pair, 8);
        return 0;
    }
    case 340: { /* prlimit64 (pid, resource, new, old): new ones are accepted, nothing changes */
        if (frame->esi) {
            if (!linux_user_range(frame->esi, 16)) return -EFAULT;
            unsigned long long pair[2];
            resource_limit(b, &pair[0], &pair[1]);
            memcpy((void *)(uintptr_t)frame->esi, pair, 16);
        }
        return 0;
    }
    case 242: /* sched_getaffinity: one processor */
        if (b < 4 || !linux_user_range(c, b < 128 ? b : 128)) return -LINUX_EINVAL;
        memset((void *)(uintptr_t)c, 0, (int)(b < 128 ? b : 128)); *(unsigned char *)(uintptr_t)c = 1;
        return 4;
    case 77: /* getrusage */
        if (!linux_user_range(b, 72)) return -EFAULT;
        memset((void *)(uintptr_t)b, 0, 72);
        return 0;
    case 266:
    case 406: /* clock_getres, clock_getres_time64: a microsecond */
        if (b) {
            unsigned int words = frame->eax == 406 ? 4 : 2;
            if (!linux_user_range(b, words * 4)) return -EFAULT;
            memset((void *)(uintptr_t)b, 0, (int)words * 4);
            ((unsigned int *)(uintptr_t)b)[words == 4 ? 2 : 1] = 1000;
        }
        return 0;
    case LINUX_SYS_getcwd:
        if (!b) return -LINUX_EINVAL;
        if (!linux_user_range(a, b)) return -EFAULT;
        return fs_getcwd((char *)(uintptr_t)a, b);
    case 133: {   /* fchdir */
        OpenFile *file = get_file(a);
        if (!file) return -LINUX_EBADF;
        if (!file->directory) return -20;
        return fs_cd(file->name) ? -ENOENT : 0;
    }
    case 180:
    case 181: {   /* pread64, pwrite64: offset in esi (low) and edi (high) */
        OpenFile *file = get_file(a);
        if (!file) return -LINUX_EBADF;
        if (file->pipe || file->terminal) return -ESPIPE;
        if (frame->edi || frame->esi > 0x7fffffffU) return -LINUX_EINVAL;
        unsigned int saved = file->position;
        file->position = frame->esi;
        int result = transfer(a, b, c, frame->eax == 181);
        file->position = saved;
        return result;
    }
    case 330: {   /* dup3 */
        OpenFile *file = get_file(a);
        if (!file) return -LINUX_EBADF;
        if (a == b || (c & ~O_CLOEXEC)) return -LINUX_EINVAL;
        if (b >= FD_COUNT) return -LINUX_EBADF;
        if (files[b]) close_fd(b);
        files[b] = file; file->refs++; descriptor_flags[b] = c & O_CLOEXEC ? 1 : 0;
        return (int)b;
    }
    case 13: {   /* time */
        unsigned int sec, ms;
        realtime(clock_ms(), &sec, &ms);
        if (a) { if (!linux_user_range(a, 4)) return -EFAULT; memcpy((void *)(uintptr_t)a, &sec, 4); }
        return (int)sec;
    }
    case 116: {   /* sysinfo */
        if (!linux_user_range(a, 64)) return -EFAULT;
        unsigned int *info = (unsigned int *)(uintptr_t)a;
        memset(info, 0, 64);
        info[0] = clock_ms() / 1000;               /* uptime */
        info[4] = memory_available() + (64U << 20);   /* totalram, approximately */
        info[5] = memory_available();               /* freeram */
        ((unsigned short *)info)[20] = (unsigned short)linux_task_count();   /* procs */
        info[13] = 1;                               /* mem_unit */
        return 0;
    }
    case 102: {   /* socketcall(call, args): the same calls through one entry */
        static const unsigned short numbers[21] = {0, 359, 361, 362, 363, 364, 367, 368, 360, 369, 371,
                                                   369, 371, 373, 366, 365, 370, 372, 364, 337, 345};
        static const unsigned char counts[21] = {0, 3, 3, 3, 2, 3, 3, 3, 4, 4, 4, 6, 6, 2, 5, 5, 3, 3, 4, 5, 4};
        if (a < 1 || a > 20) return -LINUX_EINVAL;
        unsigned int args[6] = {0, 0, 0, 0, 0, 0};
        if (!linux_user_range(b, counts[a] * 4)) return -EFAULT;
        memcpy(args, (const void *)(uintptr_t)b, counts[a] * 4U);
        if (a == 9 || a == 10) args[4] = args[5] = 0;   /* send, recv: no address */
        if (a == 5) args[3] = 0;                         /* accept: accept4 without flags */
        return socket_call(numbers[a], args);
    }
    case 337: case 345: case 359: case 360: case 361: case 362: case 363: case 364: case 365:
    case 366: case 367: case 368: case 369: case 370: case 371: case 372: case 373: {
        unsigned int args[6] = {a, b, c, frame->esi, frame->edi, frame->ebp};
        return socket_call(frame->eax, args);
    }
    case 254: return (int)a <= 0 ? -LINUX_EINVAL : epoll_create(0);   /* epoll_create(size) */
    case 329: return epoll_create(a);                                     /* epoll_create1(flags) */
    case 255: return epoll_control(a, b, c, frame->esi);                  /* epoll_ctl */
    case 256: case 319: {   /* epoll_wait, epoll_pwait(epfd, events, maximum, timeout ms[, sigmask]) */
        int timeout = (int)frame->esi;
        return epoll_wait(a, b, c, timeout <= 0 ? 0 : linux_task_deadline((unsigned int)timeout), timeout == 0, timeout < 0);
    }
    case 441: {   /* epoll_pwait2(epfd, events, maximum, timespec64, sigmask, size) */
        if (!frame->esi) return epoll_wait(a, b, c, 0, 0, 1);
        if (!linux_user_range(frame->esi, 16)) return -EFAULT;
        const unsigned int *t = (const unsigned int *)(uintptr_t)frame->esi;
        unsigned int ms = t[0] * 1000U + t[2] / 1000000U;
        return epoll_wait(a, b, c, ms ? linux_task_deadline(ms) : 0, ms == 0, 0);
    }
    case LINUX_SYS_poll: {   /* poll(fds, nfds, timeout ms) */
        int timeout = (int)c;
        return poll_files(a, b, timeout < 0 ? 0 : linux_task_deadline((unsigned int)timeout), timeout == 0, timeout < 0);
    }
    case 309:
    case 414: {   /* ppoll, ppoll_time64(fds, nfds, timespec, sigmask, size) */
        if (!c) return poll_files(a, b, 0, 0, 1);
        unsigned int words = frame->eax == 414 ? 4 : 2;
        if (!linux_user_range(c, words * 4)) return -EFAULT;
        const unsigned int *t = (const unsigned int *)(uintptr_t)c;
        unsigned int ms = t[0] * 1000U + t[words == 4 ? 2 : 1] / 1000000U;
        return poll_files(a, b, ms ? linux_task_deadline(ms) : 0, ms == 0, 0);
    }
    case 142:
    case 82: {   /* _newselect(nfds, read, write, except, timeval), old select */
        if (frame->eax == 82) {   /* one argument: a block of five */
            if (!linux_user_range(a, 20)) return -EFAULT;
            const unsigned int *args = (const unsigned int *)(uintptr_t)a;
            a = args[0]; b = args[1]; c = args[2]; frame->esi = args[3]; frame->edi = args[4];
        }
        unsigned int deadline = 0; int immediate = 0, forever = 1;
        if (frame->edi) {
            if (!linux_user_range(frame->edi, 8)) return -EFAULT;
            const unsigned int *t = (const unsigned int *)(uintptr_t)frame->edi;
            unsigned int ms = t[0] * 1000U + t[1] / 1000U;
            forever = 0; immediate = ms == 0; deadline = ms ? linux_task_deadline(ms) : 0;
        }
        return select_files(a, b, c, frame->esi, deadline, immediate, forever);
    }
    case 308:
    case 413: {   /* pselect6, pselect6_time64: timespec */
        unsigned int deadline = 0; int immediate = 0, forever = 1;
        if (frame->edi) {
            unsigned int words = frame->eax == 413 ? 4 : 2;
            if (!linux_user_range(frame->edi, words * 4)) return -EFAULT;
            const unsigned int *t = (const unsigned int *)(uintptr_t)frame->edi;
            unsigned int ms = t[0] * 1000U + t[words == 4 ? 2 : 1] / 1000000U;
            forever = 0; immediate = ms == 0; deadline = ms ? linux_task_deadline(ms) : 0;
        }
        return select_files(a, b, c, frame->esi, deadline, immediate, forever);
    }
    case 268:
    case 269: {   /* statfs64, fstatfs64(path or fd, size, buf) */
        if (b < 84 || !linux_user_range(c, 84)) return -EFAULT;
        unsigned int *out = (unsigned int *)(uintptr_t)c;
        memset(out, 0, 84);
        unsigned int free_kib = 0, free_files = 0;
        fs_space("/", &free_kib, &free_files);
        out[0] = 0xef53;              /* EXT2_SUPER_MAGIC */
        out[1] = 1024;                /* f_bsize */
        out[2] = free_kib * 2; out[4] = free_kib; out[6] = free_kib;   /* blocks, free, available */
        out[8] = free_files * 2; out[10] = free_files;                 /* files, free files */
        out[14] = 255;                /* f_namelen */
        out[15] = 1024;               /* f_frsize */
        return 0;
    }
    case 172:   /* prctl: a thread name, little else */
        if (a == 15) return 0;
        if (a == 16) { if (!linux_user_range(b, 16)) return -EFAULT; strcpy((char *)(uintptr_t)b, "barnix"); return 0; }
        if (a == 38 || a == 39 || a == 4 || a == 3) return 0;   /* NO_NEW_PRIVS, DUMPABLE */
        return -LINUX_EINVAL;
    case 118: case 148: case 143: case 272: case 250: return 0;   /* fsync, fdatasync, flock, fadvise64(_64) */
    case 435: return -LINUX_ENOSYS;   /* clone3: glibc falls back to clone */
    case 444: case 445: case 446: return -LINUX_ENOSYS;   /* landlock: programs run without the sandbox */
    case 436: {   /* close_range(first, last, flags): CLOSE_RANGE_CLOEXEC 4 marks instead */
        if (c & ~6U) return -LINUX_EINVAL;
        for (unsigned int fd = a; fd <= b && fd < FD_COUNT; fd++) {
            if (!files[fd]) continue;
            if (c & 4U) descriptor_flags[fd] = 1; else close_fd(fd);
        }
        return 0;
    }
    case 218: {   /* mincore(address, length, vector) */
        unsigned int pages = (b + 4095U) >> 12;
        if (!linux_user_range(c, pages ? pages : 1)) return -EFAULT;
        static unsigned char resident[4096];
        if (pages > sizeof(resident)) return -LINUX_EINVAL;
        int error = linux_memory_resident(a, b, resident);
        if (!error) memcpy((void *)(uintptr_t)c, resident, pages);
        return error;
    }
    case 226: case 227: case 228: case 229: case 230: case 231:
    case 232: case 233: case 234: case 235: case 236: case 237:
        return -95;   /* extended attributes: EOPNOTSUPP, as on a file system without them */
    case 320: case 271: case 30: return 0;    /* utimensat, utimes, utime: times stay */
    case 182: case 212: case 198: case 207: case 95: case 16: case 298: return 0;   /* chown family */
    case 27: case 104: return 0;              /* alarm, setitimer: no timers yet */
    case 105: if (b && linux_user_range(b, 16)) memset((void *)(uintptr_t)b, 0, 16); return 0;   /* getitimer */
    case 205: case 80: return 0;              /* getgroups: none */
    case 209: case 211: case 164: case 171: { /* getresuid32, getresgid32, getresuid, getresgid */
        unsigned int id = permissions_uid(), width = frame->eax >= 209 ? 4 : 2;
        unsigned int addresses[3] = {a, b, c};
        for (int k = 0; k < 3; k++) {
            if (!linux_user_range(addresses[k], width)) return -EFAULT;
            memcpy((void *)(uintptr_t)addresses[k], &id, width);
        }
        return 0;
    }
    case 213: case 214: case 23: case 46: case 208: case 210: case 203: case 204: case 70: case 71:
        return 0;   /* setuid, setgid families: Barnix keeps the user */
    case 138: case 139: case 215: case 216: return (int)permissions_uid();   /* setfsuid, setfsgid: the old (same) id */
    case 193:
    case 194: {   /* truncate64(path, low, high), ftruncate64(fd, low, high) */
        char path[PATH_SIZE];
        if (frame->eax == 193) { int error = path_at(path, (unsigned int)-100, a, 0); if (error) return error; }
        else {
            OpenFile *file = get_file(a);
            if (!file) return -LINUX_EBADF;
            if (file->pipe || file->terminal || file->directory || file->device) return -LINUX_EINVAL;
            strcpy(path, file->name);
        }
        if (c) return -EFBIG;
        int size = fs_file_size(path);
        if (size < 0) return -ENOENT;
        if ((unsigned int)size == b) return 0;
        if (!b) return fs_write(path, "", 0) ? -EIO : 0;
        if (b > (unsigned int)size) {   /* longer: zeroes at the end */
            static const char zero[1024];
            for (unsigned int at = (unsigned int)size; at < b;) {
                unsigned int part = b - at > sizeof(zero) ? sizeof(zero) : b - at;
                if (fs_pwrite(path, at, zero, part, 0) < 0) return -EIO;
                at += part;
            }
            return 0;
        }
        return -LINUX_EINVAL;   /* shorter, not to zero: not supported yet */
    }
    case 328:
    case 323: {   /* eventfd2(count, flags), eventfd(count) */
        unsigned int flags = frame->eax == 328 ? b : 0;
        if (flags & ~(1U | O_NONBLOCK | O_CLOEXEC)) return -LINUX_EINVAL;
        int fd = free_fd(0);
        if (fd < 0) return fd;
        OpenFile *file = 0;
        for (int i = 0; i < FILE_COUNT; i++) if (!descriptions[i].refs) { file = &descriptions[i]; break; }
        if (!file) return -ENFILE;
        memset(file, 0, sizeof(*file));
        file->refs = 1; file->event = 1; file->semaphore = flags & 1; file->counter = a;
        file->flags = O_RDWR | (flags & O_NONBLOCK);
        strcpy(file->name, "anon_inode:[eventfd]");
        files[fd] = file; descriptor_flags[fd] = flags & O_CLOEXEC ? 1 : 0;
        return fd;
    }
    case LINUX_SYS_chdir: {
        char path[PATH_SIZE]; int error = copy_path(path, a);
        return error ? error : fs_cd(path) ? -ENOENT : 0;
    }
    case LINUX_SYS_access:
    case 307:
    case 439: { /* access, faccessat, faccessat2 */
        unsigned int dirfd = (unsigned int)-100;
        if (frame->eax != LINUX_SYS_access) { dirfd = a; a = b; b = c; }
        char path[PATH_SIZE]; int error = path_at(path, dirfd, a, 0);
        if (error) return error;
        if (b & ~7U) return -LINUX_EINVAL;
        int own, kind = proc_path(path, 1, &own);
        if (kind < 0) return kind;
        if (own >= 0) return 0;
        if (kind) return (b & 2) || ((b & 1) && kind != LINUX_PROC_DIR) ? -13 : 0;
        if (!strncmp(path, "/dev/", 5) && (!strcmp(path + 5, "null") || !strcmp(path + 5, "zero") ||
            !strcmp(path + 5, "urandom") || !strcmp(path + 5, "random") || !strcmp(path + 5, "tty"))) return 0;
        if (virtual_file(path)) return b & 3 ? -13 : 0;   /* made by the kernel: read-only */
        if (fs_file_size(path) < 0 && !fs_is_dir(path)) return -ENOENT;
        if(((b&4)&&!check_permission(path,'r'))||((b&2)&&!check_permission(path,'w'))||((b&1)&&!check_permission(path,'x')))return -13;
        if (b & 1) {
            FsFileInfo info;
            if (!fs_file_info(path, &info) && !(info.mode & 0111)) return -13;
        }
        return 0;
    }
    case LINUX_SYS_ioctl: {
        OpenFile *file = get_file(a);
        if (!file) return -LINUX_EBADF;
        if (file->pipe && b == 0x541b) { /* FIONREAD */
            if (!linux_user_range(c, 4)) return -EFAULT;
            memcpy((void *)(uintptr_t)c, &file->pipe->used, 4);
            return 0;
        }
        if (file->terminal) return linux_tty_ioctl(b, c);
        if (file->hardware == HARDWARE_FB) return framebuffer_ioctl(b, c);
        if (file->hardware == HARDWARE_DSP) return dsp_ioctl(b, c);
        if (file->hardware) return linux_input_ioctl((unsigned int)file->hardware - HARDWARE_INPUT, b, c);
        if (b == 0x5421) {   /* FIONBIO */
            if (!linux_user_range(c, 4)) return -EFAULT;
            if (*(const int *)(uintptr_t)c) file->flags |= O_NONBLOCK; else file->flags &= ~O_NONBLOCK;
            return 0;
        }
        if (b == 0x5451 || b == 0x5450) { descriptor_flags[a] = b == 0x5451; return 0; }   /* FIOCLEX, FIONCLEX */
        return -ENOTTY;
    }
    case LINUX_SYS_uname: {
        if (!linux_user_range(a, 6 * 65)) return -EFAULT;
        char *out = (char *)(uintptr_t)a;
        /* Programs check for Linux and a recent kernel; the version tells Barnix. */
        const char *values[6] = {"Linux", "barnix", "6.12.0-barnix", "Barnix " BARNIX_VERSION, "i686", ""};
        memset(out, 0, 6 * 65);
        for (int i = 0; i < 6; i++) strcpy(out + i * 65, values[i]);
        return 0;
    }
    case LINUX_SYS_readv:
    case LINUX_SYS_writev: {
        OpenFile *file = get_file(a);
        if (!file) return -LINUX_EBADF;
        if (file->pipe) return pipe_transfer(a, b, c, frame->eax == LINUX_SYS_writev, 1);
        if (c > 1024) return -LINUX_EINVAL;
        if (!c) return 0;
        if (!linux_user_range(b, c * 8)) return -EFAULT;
        const unsigned int *iov = (const unsigned int *)(uintptr_t)b;
        unsigned int sum = 0;
        for (unsigned int i = 0; i < c; i++) {
            if (iov[i * 2 + 1] > 0x7fffffffU - sum) return -LINUX_EINVAL;
            sum += iov[i * 2 + 1];
        }
        unsigned int total = 0;
        for (unsigned int i = 0; i < c; i++) {
            int result = transfer(a, iov[i * 2], iov[i * 2 + 1], frame->eax == LINUX_SYS_writev);
            if (result < 0) return total && result != LINUX_IO_INTERRUPT ? (int)total : result;
            total += result;
            if ((unsigned int)result < iov[i * 2 + 1]) break;
        }
        return total;
    }
    default: {   /* unknown: noted on the debug console (QEMU -debugcon), for porting programs */
        unsigned int n = frame->eax;
        char note[] = "[linux: syscall 000 is missing]\n";
        note[16] = (char)('0' + n / 100 % 10); note[17] = (char)('0' + n / 10 % 10); note[18] = (char)('0' + n % 10);
        for (const char *q = note; *q; q++) __asm__ volatile("outb %0, %1" : : "a"(*q), "Nd"((unsigned short)0xe9));
        return -LINUX_ENOSYS;
    }
    }
}
