#ifndef BARNIX_LINUX_EXEC_H
#define BARNIX_LINUX_EXEC_H
#include "linux_abi.h"
int linux_run_image(const void *image, unsigned int size, int argc,
                    const char *const *argv, int *status);
int linux_run(const char *path, int argc, const char *const *argv, int *status);
/* Memory for big Linux programs before a native program takes the rest:
 * the exec buffer and the large arena, and with_processes the fork snapshots (GCC). */
int linux_toolchain_prepare(int with_processes);
void linux_toolchain_release(void);
int linux_user_range(unsigned int address, unsigned int size);
void linux_syscall_reset(void);
void linux_syscall_exec(void);
void linux_syscall_set_exe(const char *path);
/* /proc/PID/cmdline: the arguments, each ending in a zero byte. */
void linux_syscall_set_cmdline(const char *arguments, unsigned int size);
/* Whether fd of the running process is the terminal (a Barnix program's output). */
int linux_files_terminal(unsigned int fd);
void linux_screen_release(void);
void linux_dsp_reset(void);
int linux_dsp_active(void);   /* /dev/dsp just got room: the timer wakes its writer */   /* /dev/dsp's stream stops */   /* after a launch that used /dev/fb0 */
int linux_execve(unsigned int path, unsigned int argv, unsigned int envp);
void linux_exec_apply(LinuxTrapFrame *frame);
void linux_run_commands(void);
void linux_abi_selftest(int require_big_file, int require_gcc, int require_compile,
                        int require_libc, int require_stdlib_compile);
#endif
