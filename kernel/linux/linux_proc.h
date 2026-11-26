#ifndef BARNIX_LINUX_PROC_H
#define BARNIX_LINUX_PROC_H
/* /proc for Linux programs (ps, top, htop, free): made from the kernel's
 * tables when read, nothing on disk. Paths are absolute. */
enum { LINUX_PROC_FILE = 1, LINUX_PROC_DIR, LINUX_PROC_LINK };
int linux_proc_init(void);
/* What path is: 0 when it is not under /proc (or leads out of it through a
 * link such as /proc/self/exe: out is that path), -2 when missing, else a
 * kind with out the path through /proc's links (/proc/self -> /proc/7).
 * follow: a link at the end is followed too. */
int linux_proc_lookup(const char *path, int follow, char *out);
/* A file's text (path as linux_proc_lookup gave it): its length, -2 when gone. */
int linux_proc_read(const char *path, const char **text);
/* A link's target, -2 when gone. */
int linux_proc_link(const char *path, char *out);
/* Folder entries one by one: 1 with name and type (4 folder, 8 file, 10
 * link), 0 after the last. */
int linux_proc_entry(const char *path, unsigned int index, char *name, unsigned int *type);

/* File tables (linux_syscall.c), for /proc/PID. */
const char *linux_files_exe(unsigned int table);
unsigned int linux_files_cmdline(unsigned int table, const char **arguments);
int linux_files_link(unsigned int table, unsigned int fd, char *out);   /* 0 when fd is open */
unsigned int linux_files_umask(unsigned int table);
#endif
