/* /proc for Linux programs: see linux_proc.h. Every read makes the text
 * again from the task, file and page tables. */
#include <stdint.h>
#include "linux_proc.h"
#include "linux_task.h"
#include "linux_memory.h"
#include "linux_pages.h"
#include "linux_tty.h"
#include "barnix.h"
#include "fs.h"
#include "memory.h"
#include "irq.h"
#include "rtc.h"
#include "timer.h"
#include "version.h"
#include "permissions.h"
void net_random(void *out, unsigned int length);

enum { TEXT_SIZE = 65536, PATH_MAX_PROC = 512, ENOENT = 2 };
static char *text;
static unsigned int used;
int linux_proc_init(void)
{
    if (!text) text = memory_kernel_alloc(TEXT_SIZE);
    return text ? 0 : -12;
}

/* ---- text building */
static void put(const char *s) { while (*s && used + 1 < TEXT_SIZE) text[used++] = *s++; }
static void put_char(char c) { if (used + 1 < TEXT_SIZE) text[used++] = c; }
static void put_uint(unsigned long long v)
{
    char digits[24]; int n = 0;
    do { digits[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) put_char(digits[--n]);
}
static void put_int(long long v) { if (v < 0) { put_char('-'); v = -v; } put_uint((unsigned long long)v); }
static void put_hex(unsigned long long v, int width)
{
    for (int i = width - 1; i >= 0; i--) put_char("0123456789abcdef"[(v >> (i * 4)) & 15]);
}
static void put_hundredths(unsigned int ms)   /* "12.34" seconds */
{
    put_uint(ms / 1000); put_char('.');
    put_char((char)('0' + ms / 100 % 10)); put_char((char)('0' + ms / 10 % 10));
}
static void put_kb(const char *name, unsigned int kb)
{
    put(name); put(":");
    unsigned int width = 0;
    for (unsigned int v = kb; ; v /= 10) { width++; if (v < 10) break; }
    for (unsigned int i = (unsigned int)strlen(name) + 1 + width; i < 24; i++) put_char(' ');
    put_uint(kb); put(" kB\n");
}
static void put_vm(const char *name, unsigned int kb)   /* status: "VmRSS:\t    2816 kB" */
{
    put(name); put(":\t");
    unsigned int width = 0;
    for (unsigned int v = kb; ; v /= 10) { width++; if (v < 10) break; }
    for (; width < 8; width++) put_char(' ');
    put_uint(kb); put(" kB\n");
}
static void put_field(const char *name, const char *value) { put(name); put(":\t"); put(value); put_char('\n'); }
static void put_number_field(const char *name, long long value) { put(name); put(":\t"); put_int(value); put_char('\n'); }

/* ---- the tree */
static const char *const top_files[] = {
    "meminfo", "stat", "uptime", "loadavg", "cpuinfo", "version", "mounts", "filesystems",
    "cmdline", "swaps", "devices", "partitions", 0
};
static const char *const sys_files[] = {
    "sys/kernel/osrelease", "sys/kernel/ostype", "sys/kernel/hostname", "sys/kernel/domainname",
    "sys/kernel/version", "sys/kernel/pid_max", "sys/kernel/threads-max", "sys/kernel/cap_last_cap",
    "sys/kernel/ngroups_max", "sys/kernel/random/boot_id", "sys/kernel/random/uuid",
    "sys/kernel/random/entropy_avail", "sys/vm/overcommit_memory", "sys/vm/max_map_count",
    "sys/fs/file-max", "sys/fs/nr_open", "sys/fs/pipe-max-size", "sys/net/core/somaxconn", 0
};
static const char *const process_files[] = {
    "stat", "statm", "status", "cmdline", "comm", "environ", "maps", "mounts", "mountinfo",
    "limits", "io", "oom_score", "oom_score_adj", "loginuid", "sessionid", "cgroup", "wchan", "syscall", 0
};
static const char *const process_links[] = {"exe", "cwd", "root", 0};
static int listed(const char *const *names, const char *name)
{
    for (unsigned int i = 0; names[i]; i++) if (!strcmp(names[i], name)) return 1;
    return 0;
}
enum { N_ROOT = 1, N_TOP, N_SYS_DIR, N_SYS, N_SELF, N_THREAD_SELF, N_PROCESS, N_TASKS, N_FILE, N_LINK, N_FDS, N_FD };
typedef struct {
    int what, pid, fd, in_task;   /* pid: the thread whose data it is */
    const char *name;             /* a file's name, or the sys path */
    LinuxTaskInfo info;
} Node;
static int number(const char **p)
{
    const char *q = *p;
    long long value = 0;
    if (*q < '0' || *q > '9') return -1;
    while (*q >= '0' && *q <= '9') { value = value * 10 + (*q++ - '0'); if (value > 0x7fffffff) return -1; }
    if (*q && *q != '/') return -1;
    *p = q;
    return (int)value;
}
/* A path without links in it: its node, or -2. */
static int parse(const char *path, Node *n)
{
    memset(n, 0, sizeof(*n));
    if (strncmp(path, "/proc", 5) || (path[5] && path[5] != '/')) return -ENOENT;
    const char *p = path + 5;
    if (!*p || !strcmp(p, "/")) { n->what = N_ROOT; return LINUX_PROC_DIR; }
    p++;
    if (!strcmp(p, "self")) { n->what = N_SELF; return LINUX_PROC_LINK; }
    if (!strcmp(p, "thread-self")) { n->what = N_THREAD_SELF; return LINUX_PROC_LINK; }
    if (listed(top_files, p)) { n->what = N_TOP; n->name = p; return LINUX_PROC_FILE; }
    if (!strncmp(p, "sys", 3) && (!p[3] || p[3] == '/')) {
        unsigned int length = (unsigned int)strlen(p);
        for (unsigned int i = 0; sys_files[i]; i++) {
            if (!strcmp(sys_files[i], p)) { n->what = N_SYS; n->name = sys_files[i]; return LINUX_PROC_FILE; }
            if (!strncmp(sys_files[i], p, length) && sys_files[i][length] == '/') { n->what = N_SYS_DIR; n->name = p; return LINUX_PROC_DIR; }
        }
        return -ENOENT;
    }
    int pid = number(&p);
    if (pid <= 0 || linux_task_info(pid, &n->info)) return -ENOENT;
    n->pid = pid;
    for (;;) {
        if (!*p) { n->what = N_PROCESS; return LINUX_PROC_DIR; }
        p++;
        if (!n->in_task && !strncmp(p, "task", 4) && (!p[4] || p[4] == '/')) {
            p += 4;
            if (!*p) { n->what = N_TASKS; return LINUX_PROC_DIR; }
            p++;
            int tid = number(&p);
            int tgid = n->info.tgid;
            if (tid <= 0 || linux_task_info(tid, &n->info) || n->info.tgid != tgid) return -ENOENT;
            n->pid = tid; n->in_task = 1;
            continue;
        }
        break;
    }
    if (!strncmp(p, "fd", 2) && (!p[2] || p[2] == '/')) {
        if (!p[2]) { n->what = N_FDS; return LINUX_PROC_DIR; }
        p += 3;
        char target[PATH_MAX_PROC];
        int fd = number(&p);
        if (fd < 0 || *p || !n->info.space || linux_files_link(n->info.files, (unsigned int)fd, target)) return -ENOENT;
        n->what = N_FD; n->fd = fd;
        return LINUX_PROC_LINK;
    }
    if (listed(process_files, p)) { n->what = N_FILE; n->name = p; return LINUX_PROC_FILE; }
    if (listed(process_links, p)) {
        if (!n->info.space) return -ENOENT;   /* a zombie's are gone */
        n->what = N_LINK; n->name = p;
        return LINUX_PROC_LINK;
    }
    return -ENOENT;
}
static int link_target(const Node *n, char *out)
{
    int self = linux_task_pid();
    LinuxTaskInfo me;
    if (n->what == N_SELF || n->what == N_THREAD_SELF) {
        if (linux_task_info(self, &me)) return -ENOENT;
        used = 0;   /* the text buffer builds the number */
        put_uint((unsigned int)me.tgid);
        if (n->what == N_THREAD_SELF) { put("/task/"); put_uint((unsigned int)self); }
        memcpy(out, text, used); out[used] = 0;
        return 0;
    }
    if (n->what == N_FD) return linux_files_link(n->info.files, (unsigned int)n->fd, out) ? -ENOENT : 0;
    if (n->what != N_LINK) return -ENOENT;
    if (!strcmp(n->name, "root")) { strcpy(out, "/"); return 0; }
    if (!strcmp(n->name, "exe")) {
        const char *exe = linux_files_exe(n->info.files);
        if (!*exe) return -ENOENT;
        strcpy(out, exe);
        return 0;
    }
    if (n->info.current) return fs_getcwd(out, PATH_MAX_PROC) < 0 ? -ENOENT : 0;
    strcpy(out, n->info.cwd[0] ? n->info.cwd : "/");
    return 0;
}

static int under_proc(const char *path) { return !strncmp(path, "/proc", 5) && (!path[5] || path[5] == '/'); }
int linux_proc_lookup(const char *path, int follow, char *out)
{
    if (!under_proc(path)) return 0;
    static char current[PATH_MAX_PROC], pending[PATH_MAX_PROC], target[PATH_MAX_PROC], next[PATH_MAX_PROC];
    if (strlen(path) >= sizeof(pending)) return -36;
    strcpy(current, "/proc"); strcpy(pending, path + 5);
    const char *p = pending;
    int kind = LINUX_PROC_DIR, links = 0;
    for (;;) {
        while (*p == '/') p++;
        if (!*p) break;
        const char *end = p;
        while (*end && *end != '/') end++;
        unsigned int length = (unsigned int)(end - p);
        if (kind != LINUX_PROC_DIR) return -20;   /* ENOTDIR */
        if (length == 1 && *p == '.') { p = end; continue; }
        if (length == 2 && p[0] == '.' && p[1] == '.') {
            char *slash = current + strlen(current);
            while (slash > current && *--slash != '/') {}
            *slash = 0;
            p = end;
            if (!under_proc(current)) {   /* /proc/.. and below: the disk */
                strcpy(out, current[0] ? current : "/");
                if (*p) { if (strcmp(out, "/")) strcat(out, "/"); while (*p == '/') p++; strcat(out, p); }
                return 0;
            }
            continue;
        }
        unsigned int at = (unsigned int)strlen(current);
        if (at + 1 + length >= sizeof(current)) return -36;
        current[at] = '/'; memcpy(current + at + 1, p, length); current[at + 1 + length] = 0;
        p = end;
        while (*p == '/') p++;
        Node node;
        kind = parse(current, &node);
        if (kind < 0) return kind;
        if (kind != LINUX_PROC_LINK || (!*p && !follow)) continue;
        if (++links > 8) return -40;   /* ELOOP */
        if (link_target(&node, target)) return -ENOENT;
        if (target[0] == '/') strcpy(next, target);
        else {
            if (node.what == N_FD) return -ENOENT;   /* pipe:[1] and such: no path */
            current[at] = 0;   /* relative to the link's folder: self -> 7 */
            strcpy(next, current); strcat(next, "/"); strcat(next, target);
        }
        if (*p) { if (strlen(next) + 1 + strlen(p) >= sizeof(next)) return -36; if (strcmp(next, "/")) strcat(next, "/"); strcat(next, p); }
        if (!under_proc(next)) { strcpy(out, next); return 0; }
        strcpy(pending, next + 5); p = pending;
        strcpy(current, "/proc"); kind = LINUX_PROC_DIR;
    }
    strcpy(out, current);
    return kind;
}
int linux_proc_link(const char *path, char *out)
{
    Node node;
    if (parse(path, &node) != LINUX_PROC_LINK) return -ENOENT;
    return link_target(&node, out);
}

/* ---- folders */
static int sys_entry(const char *prefix, unsigned int index, char *name, unsigned int *type)
{
    unsigned int length = (unsigned int)strlen(prefix), found = 0;
    for (unsigned int i = 0; sys_files[i]; i++) {
        const char *f = sys_files[i];
        if (strncmp(f, prefix, length) || f[length] != '/') continue;
        const char *part = f + length + 1, *end = part;
        while (*end && *end != '/') end++;
        int seen = 0;   /* listed for an earlier file already */
        for (unsigned int j = 0; j < i && !seen; j++)
            if (!strncmp(sys_files[j], f, (unsigned int)(end - f)) && (sys_files[j][end - f] == '/' || !sys_files[j][end - f]))
                seen = 1;
        if (seen) continue;
        if (found++ == index) {
            memcpy(name, part, (unsigned int)(end - part)); name[end - part] = 0;
            *type = *end ? 4 : 8;
            return 1;
        }
    }
    return 0;
}
int linux_proc_entry(const char *path, unsigned int index, char *name, unsigned int *type)
{
    Node n;
    if (parse(path, &n) != LINUX_PROC_DIR) return -ENOENT;
    if (index < 2) { strcpy(name, index ? ".." : "."); *type = 4; return 1; }
    index -= 2;
    if (n.what == N_ROOT) {
        static const char *const dirs[] = {"sys", 0}, *const links[] = {"self", "thread-self", 0};
        for (unsigned int i = 0; top_files[i]; i++) if (!index--) { strcpy(name, top_files[i]); *type = 8; return 1; }
        for (unsigned int i = 0; dirs[i]; i++) if (!index--) { strcpy(name, dirs[i]); *type = 4; return 1; }
        for (unsigned int i = 0; links[i]; i++) if (!index--) { strcpy(name, links[i]); *type = 10; return 1; }
        for (int pid = linux_task_next(0, 0); pid; pid = linux_task_next(pid, 0))
            if (!index--) { used = 0; put_uint((unsigned int)pid); memcpy(name, text, used); name[used] = 0; *type = 4; return 1; }
        return 0;
    }
    if (n.what == N_SYS_DIR) return sys_entry(n.name, index, name, type);
    if (n.what == N_TASKS) {
        for (int tid = linux_task_next(0, n.info.tgid); tid; tid = linux_task_next(tid, n.info.tgid))
            if (!index--) { used = 0; put_uint((unsigned int)tid); memcpy(name, text, used); name[used] = 0; *type = 4; return 1; }
        return 0;
    }
    if (n.what == N_FDS) {
        char target[PATH_MAX_PROC];
        if (!n.info.space) return 0;
        for (unsigned int fd = 0; fd < 1024; fd++) {
            if (linux_files_link(n.info.files, fd, target)) continue;
            if (!index--) { used = 0; put_uint(fd); memcpy(name, text, used); name[used] = 0; *type = 10; return 1; }
        }
        return 0;
    }
    /* a process (or a thread in task/) */
    for (unsigned int i = 0; process_files[i]; i++) if (!index--) { strcpy(name, process_files[i]); *type = 8; return 1; }
    for (unsigned int i = 0; process_links[i]; i++) if (!index--) { strcpy(name, process_links[i]); *type = 10; return 1; }
    if (!index--) { strcpy(name, "fd"); *type = 4; return 1; }
    if (!n.in_task && !index--) { strcpy(name, "task"); *type = 4; return 1; }
    return 0;
}

/* ---- the files */
static void cpuid(unsigned int leaf, unsigned int *r)
{
    __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(leaf), "c"(0));
}
static void cpu_info(void)
{
    unsigned int r[4], vendor[4] = {0, 0, 0, 0}, brand[13];
    cpuid(0, r);
    vendor[0] = r[1]; vendor[1] = r[3]; vendor[2] = r[2];
    cpuid(1, r);
    unsigned int signature = r[0], ecx = r[2], edx = r[3];
    unsigned int family = (signature >> 8) & 15, model = (signature >> 4) & 15;
    if (family == 15) family += (signature >> 20) & 255;
    if (family >= 6) model |= ((signature >> 16) & 15) << 4;
    memset(brand, 0, sizeof(brand));
    cpuid(0x80000000U, r);
    if (r[0] >= 0x80000004U) for (unsigned int i = 0; i < 3; i++) cpuid(0x80000002U + i, brand + i * 4);
    const char *name = (const char *)brand;
    while (*name == ' ') name++;
    unsigned int mhz = timer_tsc_per_ms() / 1000;
    put_field("processor\t", "0");
    put_field("vendor_id\t", (const char *)vendor);
    put("cpu family\t:\t"); put_uint(family); put_char('\n');
    put("model\t\t:\t"); put_uint(model); put_char('\n');
    put_field("model name\t", *name ? name : "i686");
    put("stepping\t:\t"); put_uint(signature & 15); put_char('\n');
    put("cpu MHz\t\t:\t"); put_uint(mhz); put(".000\n");
    put_field("physical id\t", "0"); put_field("siblings\t", "1"); put_field("core id\t\t", "0");
    put_field("cpu cores\t", "1"); put_field("fpu\t\t", "yes"); put_field("wp\t\t", "yes");
    static const char *const edx_names[32] = {
        "fpu", "vme", "de", "pse", "tsc", "msr", "pae", "mce", "cx8", "apic", 0, "sep", "mtrr", "pge", "mca", "cmov",
        "pat", "pse36", 0, "clflush", 0, 0, 0, "mmx", "fxsr", "sse", "sse2", 0, "ht", 0, 0, 0
    };
    static const char *const ecx_names[32] = {
        "pni", "pclmulqdq", 0, 0, 0, 0, 0, 0, 0, "ssse3", 0, 0, "fma", "cx16", 0, 0,
        0, 0, 0, "sse4_1", "sse4_2", 0, "movbe", "popcnt", 0, "aes", "xsave", 0, "avx", "f16c", "rdrand", 0
    };
    put("flags\t\t:");
    for (unsigned int i = 0; i < 32; i++) if ((edx >> i & 1) && edx_names[i]) { put_char(' '); put(edx_names[i]); }
    for (unsigned int i = 0; i < 32; i++) if ((ecx >> i & 1) && ecx_names[i]) { put_char(' '); put(ecx_names[i]); }
    put_char('\n');
    put("bogomips\t:\t"); put_uint(mhz * 2); put(".00\n\n");
}
static void mem_info(void)
{
    unsigned int pool, pool_used;
    linux_pages_usage(&pool, &pool_used);
    unsigned int total = memory_total() / 1024, free = (memory_available() + (pool - pool_used)) / 1024;
    if (free > total) free = total;
    put_kb("MemTotal", total); put_kb("MemFree", free); put_kb("MemAvailable", free);
    put_kb("Buffers", 0); put_kb("Cached", 0); put_kb("SwapCached", 0);
    put_kb("Active", pool_used / 1024); put_kb("Inactive", 0);
    put_kb("SwapTotal", 0); put_kb("SwapFree", 0); put_kb("Dirty", 0); put_kb("Writeback", 0);
    put_kb("AnonPages", pool_used / 1024); put_kb("Mapped", 0); put_kb("Shmem", 0);
    put_kb("KReclaimable", 0); put_kb("Slab", 0); put_kb("SReclaimable", 0); put_kb("SUnreclaim", 0);
    put_kb("KernelStack", 0); put_kb("PageTables", 0);
    put_kb("CommitLimit", total); put_kb("Committed_AS", pool_used / 1024);
    put_kb("VmallocTotal", 0); put_kb("VmallocUsed", 0);
    put("HugePages_Total:       0\nHugePages_Free:        0\n");
    put_kb("Hugepagesize", 4096);
}
static unsigned int now_seconds(void)
{
    unsigned int seconds, ms;
    rtc_unix_time_ms(&seconds, &ms);
    return seconds ? seconds : 1790000000U + irq_ticks() / 1000;
}
static void cpu_line(const char *name, unsigned int user, unsigned int idle)
{
    put(name); put_char(' '); put_uint(user); put(" 0 0 "); put_uint(idle); put(" 0 0 0 0 0 0\n");
}
static void kernel_stat(void)
{
    unsigned int up = irq_ticks(), busy = linux_task_busy_ms();
    if (busy > up) busy = up;
    cpu_line("cpu ", busy / 10, (up - busy) / 10);
    cpu_line("cpu0", busy / 10, (up - busy) / 10);
    unsigned int running = 0, threads = 0;
    LinuxTaskInfo info;
    for (int pid = linux_task_next(0, 0); pid; pid = linux_task_next(pid, 0))
        for (int tid = linux_task_next(0, pid); tid; tid = linux_task_next(tid, pid)) {
            threads++;
            if (!linux_task_info(tid, &info) && info.state == 'R') running++;
        }
    put("intr 0\nctxt 0\nbtime "); put_uint(now_seconds() - up / 1000);
    put("\nprocesses "); put_uint(threads);
    put("\nprocs_running "); put_uint(running ? running : 1);
    put("\nprocs_blocked 0\nsoftirq 0\n");
}
static void sys_text(const char *name)
{
    const char *leaf = name + strlen(name);
    while (leaf > name && leaf[-1] != '/') leaf--;
    if (!strcmp(leaf, "osrelease")) put("6.12.0-barnix");
    else if (!strcmp(leaf, "ostype")) put("Linux");
    else if (!strcmp(leaf, "hostname")) put("barnix");
    else if (!strcmp(leaf, "domainname")) put("(none)");
    else if (!strcmp(leaf, "version")) put("#1 Barnix " BARNIX_VERSION);
    else if (!strcmp(leaf, "pid_max")) put("32768");
    else if (!strcmp(leaf, "threads-max")) put_uint(LINUX_TASK_LIMIT);
    else if (!strcmp(leaf, "cap_last_cap")) put("40");
    else if (!strcmp(leaf, "ngroups_max")) put("65536");
    else if (!strcmp(leaf, "boot_id") || !strcmp(leaf, "uuid")) {
        static unsigned char boot[16];
        unsigned char fresh[16];
        if (!boot[6]) { net_random(boot, 16); boot[6] = (unsigned char)((boot[6] & 15) | 0x40); boot[8] = (unsigned char)((boot[8] & 0x3f) | 0x80); }
        const unsigned char *id = boot;
        if (!strcmp(leaf, "uuid")) {
            net_random(fresh, 16); fresh[6] = (unsigned char)((fresh[6] & 15) | 0x40); fresh[8] = (unsigned char)((fresh[8] & 0x3f) | 0x80);
            id = fresh;
        }
        for (unsigned int i = 0; i < 16; i++) { if (i == 4 || i == 6 || i == 8 || i == 10) put_char('-'); put_hex(id[i], 2); }
    }
    else if (!strcmp(leaf, "entropy_avail")) put("256");
    else if (!strcmp(leaf, "overcommit_memory")) put("0");
    else if (!strcmp(leaf, "max_map_count")) put("65530");
    else if (!strcmp(leaf, "file-max")) put("256");
    else if (!strcmp(leaf, "nr_open")) put("64");
    else if (!strcmp(leaf, "pipe-max-size")) put("4096");
    else if (!strcmp(leaf, "somaxconn")) put("4096");
    put_char('\n');
}
static void top_text(const char *name)
{
    unsigned int up = irq_ticks();
    if (!strcmp(name, "meminfo")) mem_info();
    else if (!strcmp(name, "stat")) kernel_stat();
    else if (!strcmp(name, "uptime")) {
        unsigned int busy = linux_task_busy_ms();
        put_hundredths(up); put_char(' '); put_hundredths(busy < up ? up - busy : 0); put_char('\n');
    } else if (!strcmp(name, "loadavg")) {
        unsigned int threads = 0, running = 0; int last = 0;
        LinuxTaskInfo info;
        for (int pid = linux_task_next(0, 0); pid; pid = linux_task_next(pid, 0))
            for (int tid = linux_task_next(0, pid); tid; tid = linux_task_next(tid, pid)) {
                threads++; if (tid > last) last = tid;
                if (!linux_task_info(tid, &info) && info.state == 'R') running++;
            }
        put("0.00 0.00 0.00 "); put_uint(running ? running : 1); put_char('/'); put_uint(threads);
        put_char(' '); put_uint((unsigned int)last); put_char('\n');
    } else if (!strcmp(name, "cpuinfo")) cpu_info();
    else if (!strcmp(name, "version")) put("Linux version 6.12.0-barnix (barnix@barnix) (gcc) #1 Barnix " BARNIX_VERSION "\n");
    else if (!strcmp(name, "mounts")) put("/dev/root / ext2 rw,relatime 0 0\nproc /proc proc rw,nosuid,nodev,noexec,relatime 0 0\n");
    else if (!strcmp(name, "filesystems")) put("\text2\nnodev\tproc\n");
    else if (!strcmp(name, "cmdline")) put("BOOT_IMAGE=/boot/barnix\n");
    else if (!strcmp(name, "swaps")) put("Filename\t\t\t\tType\t\tSize\t\tUsed\t\tPriority\n");
    else if (!strcmp(name, "devices")) put("Character devices:\n  1 mem\n  4 tty\n  5 /dev/tty\n\nBlock devices:\n");
    else if (!strcmp(name, "partitions")) put("major minor  #blocks  name\n\n");
}
static void process_name(const LinuxTaskInfo *info, char *out)
{
    const char *exe = linux_files_exe(info->files), *base = exe;
    for (const char *q = exe; *q; q++) if (*q == '/') base = q + 1;
    unsigned int n = 0;
    while (base[n] && n < 15) { out[n] = base[n]; n++; }
    out[n] = 0;
}
static int has_terminal(const LinuxTaskInfo *info) { return info->sid == 1 || linux_tty_foreground() == info->pgid; }
static void process_text(const Node *node)
{
    const LinuxTaskInfo *info = &node->info;
    const char *name = node->name;
    char comm[16];
    process_name(info, comm);
    unsigned int mapped = 0, resident = 0;
    if (info->space) linux_space_usage(info->space, &mapped, &resident);
    unsigned int uid = permissions_uid();
    if (!strcmp(name, "stat")) {
        put_int(info->pid); put(" ("); put(comm); put(") "); put_char(info->state); put_char(' ');
        put_int(info->ppid); put_char(' '); put_int(info->pgid); put_char(' '); put_int(info->sid); put_char(' ');
        put_uint(has_terminal(info) ? 1025 : 0); put_char(' ');
        put_int(has_terminal(info) ? linux_tty_foreground() : -1);
        put(" 4194304 0 0 0 0 "); put_uint((node->in_task ? info->cpu_ms : info->process_cpu_ms) / 10); put(" 0 0 0 20 0 ");
        put_uint((unsigned int)info->threads); put(" 0 "); put_uint(info->start_ms / 10); put_char(' ');
        put_uint((unsigned long long)mapped * 4096); put_char(' '); put_uint(resident);
        put(" 4294967295 0 0 "); put_uint(info->space ? info->space->stack_top : 0);
        put(" 0 0 "); put_uint((unsigned int)info->pending); put_char(' '); put_uint((unsigned int)info->blocked);
        put_char(' '); put_uint((unsigned int)info->ignored); put_char(' '); put_uint((unsigned int)info->caught);
        put(" 0 0 0 17 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n");
    } else if (!strcmp(name, "statm")) {
        put_uint(mapped); put_char(' '); put_uint(resident); put(" 0 0 0 "); put_uint(mapped); put(" 0\n");
    } else if (!strcmp(name, "status")) {
        static const char *const states[] = {"R (running)", "S (sleeping)", "Z (zombie)"};
        put_field("Name", comm);
        put("Umask:\t0"); put_char((char)('0' + (linux_files_umask(info->files) >> 6 & 7)));
        put_char((char)('0' + (linux_files_umask(info->files) >> 3 & 7))); put_char((char)('0' + (linux_files_umask(info->files) & 7)));
        put_char('\n');
        put_field("State", states[info->state == 'R' ? 0 : info->state == 'S' ? 1 : 2]);
        put_number_field("Tgid", info->tgid); put_field("Ngid", "0"); put_number_field("Pid", info->pid);
        put_number_field("PPid", info->ppid); put_field("TracerPid", "0");
        for (int k = 0; k < 2; k++) {
            put(k ? "Gid:" : "Uid:");
            for (int i = 0; i < 4; i++) { put_char('\t'); put_uint(uid); }
            put_char('\n');
        }
        put_field("FDSize", "64"); put_field("Groups", "");
        put_number_field("NStgid", info->tgid); put_number_field("NSpid", info->pid);
        put_number_field("NSpgid", info->pgid); put_number_field("NSsid", info->sid);
        if (info->space) {
            put_vm("VmPeak", mapped * 4); put_vm("VmSize", mapped * 4); put_vm("VmLck", 0); put_vm("VmPin", 0);
            put_vm("VmHWM", resident * 4); put_vm("VmRSS", resident * 4); put_vm("RssAnon", resident * 4);
            put_vm("RssFile", 0); put_vm("RssShmem", 0); put_vm("VmData", mapped * 4);
            put_vm("VmStk", LINUX_STACK_SIZE / 1024); put_vm("VmExe", 0); put_vm("VmLib", 0);
            put_vm("VmPTE", 0); put_vm("VmSwap", 0);
        }
        put_number_field("Threads", info->threads); put_field("SigQ", "0/256");
        put("SigPnd:\t"); put_hex(info->pending, 16); put("\nShdPnd:\t0000000000000000\nSigBlk:\t"); put_hex(info->blocked, 16);
        put("\nSigIgn:\t"); put_hex(info->ignored, 16); put("\nSigCgt:\t"); put_hex(info->caught, 16);
        const char *caps = uid ? "0000000000000000" : "000001ffffffffff";
        put("\nCapInh:\t0000000000000000\nCapPrm:\t"); put(caps); put("\nCapEff:\t"); put(caps);
        put("\nCapBnd:\t000001ffffffffff\nCapAmb:\t0000000000000000\nNoNewPrivs:\t0\nSeccomp:\t0\n");
        put("Cpus_allowed:\t1\nCpus_allowed_list:\t0\nvoluntary_ctxt_switches:\t0\nnonvoluntary_ctxt_switches:\t0\n");
    } else if (!strcmp(name, "cmdline")) {
        const char *arguments;
        unsigned int size = info->space ? linux_files_cmdline(info->files, &arguments) : 0;
        if (size > TEXT_SIZE - used) size = TEXT_SIZE - used;
        memcpy(text + used, arguments, size); used += size;
    } else if (!strcmp(name, "comm")) { put(comm); put_char('\n'); }
    else if (!strcmp(name, "maps") && info->space) {
        const LinuxSpace *space = info->space;
        unsigned int address = 0, end, prot;
        while (linux_space_region(space, &address, &end, &prot)) {
            put_hex(address, 8); put_char('-'); put_hex(end, 8); put_char(' ');
            put(prot & 1 ? "r" : "-"); put(prot & 2 ? "w" : "-"); put(prot == 1 ? "x" : "-");
            put("p 00000000 00:00 0");
            if (space->stack_top > address && space->stack_top <= end) put("                          [stack]");
            else if (space->heap_base >= address && space->heap_base < end) put("                          [heap]");
            put_char('\n');
            if (!end || end >= 0xfffff000U || used + 128 >= TEXT_SIZE) break;
            address = end;
        }
    } else if (!strcmp(name, "mounts")) top_text("mounts");
    else if (!strcmp(name, "mountinfo"))
        put("1 0 8:1 / / rw,relatime - ext2 /dev/root rw\n2 1 0:4 / /proc rw,nosuid,nodev,noexec,relatime - proc proc rw\n");
    else if (!strcmp(name, "limits")) {
        put("Limit                     Soft Limit           Hard Limit           Units     \n");
        put("Max stack size            8388608              unlimited            bytes     \n");
        put("Max processes             64                   64                   processes \n");
        put("Max open files            64                   64                   files     \n");
    } else if (!strcmp(name, "io")) put("rchar: 0\nwchar: 0\nsyscr: 0\nsyscw: 0\nread_bytes: 0\nwrite_bytes: 0\ncancelled_write_bytes: 0\n");
    else if (!strcmp(name, "oom_score") || !strcmp(name, "oom_score_adj")) put("0\n");
    else if (!strcmp(name, "loginuid")) put_uint(uid);
    else if (!strcmp(name, "sessionid")) put_uint((unsigned int)info->sid);
    else if (!strcmp(name, "cgroup")) put("0::/\n");
    else if (!strcmp(name, "wchan")) put("0");
    else if (!strcmp(name, "syscall")) {   /* nr args... sp pc, or "running" */
        if (info->syscall < 0) put("running\n");
        else {
            put_int(info->syscall);
            for (int i = 0; i < 3; i++) { put(" 0x"); put_hex(info->arguments[i], 8); }
            put(" 0x0 0x0 0x0 0x"); put_hex(info->user_esp, 8); put(" 0x"); put_hex(info->user_eip, 8); put_char('\n');
        }
    }
}
int linux_proc_read(const char *path, const char **out)
{
    Node node;
    if (!text || parse(path, &node) != LINUX_PROC_FILE) return -ENOENT;
    used = 0;
    if (node.what == N_TOP) top_text(node.name);
    else if (node.what == N_SYS) sys_text(node.name);
    else process_text(&node);
    *out = text;
    return (int)used;
}
