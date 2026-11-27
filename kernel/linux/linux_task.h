#ifndef BARNIX_LINUX_TASK_H
#define BARNIX_LINUX_TASK_H
#include "linux_abi.h"
#include "linux_memory.h"
/* Threads and processes of one launch from the shell. */
#define LINUX_TASK_LIMIT 64
/* Big tables of the Linux ABI, taken once at boot (memory.c), not kernel bss. */
int linux_state_init(void);
int linux_task_count(void);   /* threads alive */
void linux_task_init(void);
LinuxSpace *linux_task_space(void);   /* the running thread's */
/* exec: a fresh space for the running thread (its old one may be shared
 * with a vfork parent), then the switch once the new image is complete. */
LinuxSpace *linux_task_fresh_space(void);
void linux_task_exec_done(LinuxSpace *fresh);
void linux_task_finish(void);
int linux_task_syscall(LinuxTrapFrame *frame);
void linux_task_fault_from_regs(LinuxTrapFrame *frame);
void linux_task_io_result(LinuxTrapFrame *frame, int result);
void linux_task_timer(LinuxTrapFrame *frame);   /* from linux_int80.S */
/* Ctrl+Alt+Backspace: ends every process of the launch; does not return. */
void linux_task_interrupt(void);
/* Before going back to ring 3: a pending signal's handler gets the frame. */
void linux_task_return(LinuxTrapFrame *frame);
/* The system call waits for an event (linux_io_event) or the deadline
 * (irq_ticks(), 0 = none) and then runs again from the start. */
void linux_task_block(LinuxTrapFrame *frame, unsigned int deadline);
/* Deadline ms from now (kept when the call runs again), and whether it passed. */
unsigned int linux_task_deadline(unsigned int ms);
int linux_task_expired(unsigned int deadline);
/* Something a blocked poll, select or terminal read may wait for happened. */
void linux_io_event(void);
/* Signals: to a process group (Ctrl+C), the handler of sig in the running
 * process (0 default, 1 ignored), the running thread's ids. */
void linux_signal_group(int pgid, int sig);
unsigned int linux_signal_handler(unsigned int sig);
int linux_signal_pending(void);
int linux_task_pid(void);
int linux_task_pgid(void);
int linux_task_sid(void);
/* sigaction, sigprocmask, sigpending, sigaltstack of the running thread. */
int linux_signal_action(unsigned int sig, unsigned int action, unsigned int old, unsigned int size);
int linux_signal_mask(unsigned int how, unsigned int set, unsigned int old, unsigned int size);
/* /proc: one thread (pid may be any thread id), 0 or -ESRCH. */
typedef struct {
    int pid, tgid, ppid, pgid, sid, threads, current;
    char state;   /* R running or ready, S waiting, Z ended */
    unsigned int start_ms, cpu_ms, process_cpu_ms, files;   /* irq_ticks(); its time, its process's; its file table */
    const LinuxSpace *space;   /* 0 for a zombie */
    const char *cwd;   /* saved at its last switch (the running one: fs_getcwd) */
    unsigned long long blocked, pending, ignored, caught;
    int syscall;   /* the one it waits in (/proc/PID/syscall), -1 running */
    unsigned int arguments[3], user_eip, user_esp;
} LinuxTaskInfo;
int linux_task_info(int pid, LinuxTaskInfo *info);
/* The next process id after after (tgid 0), or the next thread of tgid; 0 at the end. */
int linux_task_next(int after, int tgid);
unsigned int linux_task_busy_ms(void);   /* CPU time all threads used */
/* File tables (linux_syscall.c): an index each process (or CLONE_FILES group) owns. */
int linux_files_state_init(void);
void linux_files_fork(unsigned int parent, unsigned int child);
void linux_files_switch(unsigned int table, unsigned int slot);
void linux_files_exit(unsigned int table);
#endif
