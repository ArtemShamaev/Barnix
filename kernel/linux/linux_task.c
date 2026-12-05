#include "linux_task.h"
#include "linux_memory.h"
#include "linux_user.h"
#include "linux_exec.h"
#include "app_abi.h"
#include "barnix.h"
#include "fs.h"
#include "memory.h"
#include "linux_limits.h"
#include "linux_tss.h"
#include "linux_tty.h"
#include "linux_net.h"
#include "linux_input.h"
#include "audio.h"
#include "irq.h"
#include "lang.h"
#include "keyboard.h"

/* Threads of one launch. A process is the threads with one tgid; threads
 * share an address space, a file table and signal handlers (refcounted
 * pools below). One kernel stack serves everyone: a system call that has
 * to wait saves its thread's frame and another thread's frame takes its
 * place (schedule), so the kernel keeps no state on the stack across a wait.
 * Waits that are run again from the start (poll, terminal reads) rewind
 * the frame to the int 0x80 instruction. */
enum { UNUSED, RUNNING, READY, WAITING, IO_WAITING, ZOMBIE, BLOCKED, DEAD };
/* What a BLOCKED thread waits for. */
enum { WAIT_EVENT = 1, WAIT_SLEEP, WAIT_FUTEX, WAIT_VFORK };
enum { SIGNALS = 65, SA_NOCLDSTOP = 1, SA_SIGINFO = 4, SA_ONSTACK = 0x08000000, SA_RESTART = 0x10000000,
       SA_NODEFER = 0x40000000, SA_RESETHAND = 0x80000000U, SA_RESTORER = 0x04000000 };
typedef struct { unsigned int handler, flags, restorer, mask[2]; } SignalAction;
typedef unsigned long long SignalSet;
typedef struct {
    int state, pid, tgid, parent, pgid, sid, status, exit_signal;
    int wait_pid, wait_options;
    unsigned int wait_status, wait_rusage, wait_info;   /* wait_info: waitid's siginfo */
    unsigned int wake, kind, generation, woken, restart, futex_space, futex_address;
    unsigned int clear_tid, vfork_child, alt_stack, alt_size, alt_flags;
    unsigned int space, files, handlers, orig_eax, suspended, restarting, restart_wake;
    unsigned int start_ms, cpu_ms;   /* /proc: irq_ticks() at its creation, time it ran */
    SignalSet pending, blocked, suspend_mask;
    LinuxTrapFrame frame;
    unsigned long long tls_descriptor;
    unsigned char fx_state[512] __attribute__((aligned(16)));
    char cwd[512];
} Task;
static Task *tasks;
static LinuxSpace *spaces;
static unsigned int *space_refs, *file_refs, *handler_refs;
static SignalAction (*handlers)[SIGNALS];
static unsigned int current;
static int next_pid, root_status, root_pid;
static unsigned int slice_start;   /* irq_ticks() when the running thread got the CPU */
static unsigned int charged_at, busy_ms;   /* CPU time: the running thread's since charged_at */
enum { SLICE_MS = 10, KEYS_MS = 20 };
static unsigned int keys_checked;   /* irq_ticks() of the last Ctrl+C look */
static unsigned int generation;   /* linux_io_event */
static void exit_thread(LinuxTrapFrame *frame, int status, int group);
static void schedule(LinuxTrapFrame *frame);
static Task *process_leader(int tgid);
static int process_alive(int tgid);
static int sleep_on(LinuxTrapFrame *frame, unsigned int clock, unsigned int flags, unsigned int request,
                    unsigned int remain, int time64);

int linux_state_init(void)
{
    if (tasks) return 0;
    unsigned int bytes = LINUX_TASK_LIMIT * (sizeof(Task) + sizeof(LinuxSpace) + 3 * sizeof(unsigned int) + sizeof(*handlers));
    unsigned char *block = memory_kernel_alloc(bytes);
    if (!block || linux_files_state_init()) return -12;   /* no memory map yet: tried again at a launch */
    tasks = (Task *)block; block += LINUX_TASK_LIMIT * sizeof(Task);
    spaces = (LinuxSpace *)block; block += LINUX_TASK_LIMIT * sizeof(LinuxSpace);
    handlers = (SignalAction (*)[SIGNALS])block; block += LINUX_TASK_LIMIT * sizeof(*handlers);
    space_refs = (unsigned int *)block;
    file_refs = space_refs + LINUX_TASK_LIMIT;
    handler_refs = file_refs + LINUX_TASK_LIMIT;
    return 0;
}
static unsigned int take(unsigned int *refs)
{
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) if (!refs[i]) { refs[i] = 1; return i; }
    return LINUX_TASK_LIMIT;   /* never: there are as many as threads */
}
void linux_task_init(void)
{
    memset(tasks, 0, LINUX_TASK_LIMIT * sizeof(Task));
    memset(spaces, 0, LINUX_TASK_LIMIT * sizeof(LinuxSpace));
    memset(space_refs, 0, 3 * LINUX_TASK_LIMIT * sizeof(unsigned int));
    memset(handlers, 0, LINUX_TASK_LIMIT * sizeof(*handlers));
    current = 0; next_pid = 2; root_status = 0; root_pid = 1;
    Task *task = &tasks[0];
    task->state = RUNNING; task->pid = task->tgid = task->pgid = task->sid = 1;
    task->space = take(space_refs); task->files = take(file_refs); task->handlers = take(handler_refs);
    task->start_ms = charged_at = irq_ticks();
    linux_tty_reset(1);
}
/* The running thread used the CPU since the last charge (time all threads
 * waited in schedule's idle loop is nobody's). */
static void charge(void)
{
    unsigned int now = irq_ticks();
    tasks[current].cpu_ms += now - charged_at; busy_ms += now - charged_at;
    charged_at = now;
}
unsigned int linux_task_busy_ms(void) { return busy_ms; }
static char state_letter(const Task *task)
{
    if (task->state == ZOMBIE || task->state == DEAD) return 'Z';
    return task->state == RUNNING || task->state == READY ? 'R' : 'S';
}
int linux_task_info(int pid, LinuxTaskInfo *info)
{
    if (!tasks || pid <= 0) return -3;
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) {
        const Task *task = &tasks[i];
        if (!task->state || task->pid != pid) continue;
        memset(info, 0, sizeof(*info));
        info->pid = task->pid; info->tgid = task->tgid; info->ppid = task->parent;
        info->pgid = task->pgid; info->sid = task->sid; info->state = state_letter(task);
        info->start_ms = task->start_ms; info->cpu_ms = task->cpu_ms;
        if (i == current) info->cpu_ms += irq_ticks() - charged_at;
        info->process_cpu_ms = info->cpu_ms;
        info->files = task->files; info->space = &spaces[task->space];
        info->current = i == current; info->cwd = task->cwd;
        info->blocked = task->blocked; info->pending = task->pending;
        info->syscall = task->state == RUNNING || task->state == READY ? -1 : (int)task->orig_eax;
        info->arguments[0] = task->frame.ebx; info->arguments[1] = task->frame.ecx; info->arguments[2] = task->frame.edx;
        info->user_eip = task->frame.eip; info->user_esp = task->frame.user_esp;
        for (unsigned int k = 0; k < LINUX_TASK_LIMIT; k++)
            if (tasks[k].state && tasks[k].state != DEAD && tasks[k].state != ZOMBIE && tasks[k].tgid == task->tgid) {
                info->threads++;
                if (k != i) info->process_cpu_ms += tasks[k].cpu_ms + (k == current ? irq_ticks() - charged_at : 0);
                if (task->state == DEAD) { info->state = state_letter(&tasks[k]); info->space = &spaces[tasks[k].space]; }
            }
        if (task->state == ZOMBIE || !info->threads) { info->space = 0; info->state = 'Z'; }
        for (unsigned int sig = 1; sig < SIGNALS && sig <= 64; sig++) {
            unsigned int handler = handlers[task->handlers][sig].handler;
            if (handler == 1) info->ignored |= 1ULL << (sig - 1);
            else if (handler > 1) info->caught |= 1ULL << (sig - 1);
        }
        return 0;
    }
    return -3;   /* ESRCH */
}
int linux_task_next(int after, int tgid)
{
    int best = 0;
    if (!tasks) return 0;
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) {
        const Task *task = &tasks[i];
        if (!task->state || task->pid <= after || (best && task->pid >= best)) continue;
        if (task->state == DEAD && !process_alive(task->tgid)) continue;
        if (tgid ? task->tgid != tgid : task->pid != task->tgid) continue;
        best = task->pid;
    }
    return best;
}
LinuxSpace *linux_task_space(void) { return &spaces[tasks[current].space]; }
int linux_task_pid(void) { return tasks[current].pid; }
int linux_task_pgid(void) { return tasks[current].pgid; }
int linux_task_sid(void) { return tasks[current].sid; }
static void drop_space(unsigned int index)
{
    if (index < LINUX_TASK_LIMIT && space_refs[index] && !--space_refs[index]) linux_space_destroy(&spaces[index]);
}
static void drop_files(unsigned int index)
{
    if (index < LINUX_TASK_LIMIT && file_refs[index] && !--file_refs[index]) linux_files_exit(index);
}
static void drop_handlers(unsigned int index)
{
    if (index < LINUX_TASK_LIMIT && handler_refs[index]) handler_refs[index]--;
}
/* The launch is over: spaces of threads left blocked go back too. */
void linux_task_finish(void)
{
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) {
        if (space_refs[i]) { space_refs[i] = 0; linux_space_destroy(&spaces[i]); }
        if (file_refs[i]) { file_refs[i] = 0; linux_files_exit(i); }
    }
}
LinuxSpace *linux_task_fresh_space(void)
{
    unsigned int index = take(space_refs);
    space_refs[index] = 0;   /* claimed for real in linux_task_exec_done */
    return &spaces[index];
}
static void wake_vfork_parent(Task *child)
{
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++)
        if (tasks[i].state == BLOCKED && tasks[i].kind == WAIT_VFORK && tasks[i].vfork_child == (unsigned int)child->pid)
            tasks[i].woken = 1;
}
void linux_task_exec_done(LinuxSpace *fresh)
{
    Task *task = &tasks[current];
    unsigned int index = (unsigned int)(fresh - spaces);
    space_refs[index] = 1;
    unsigned int old = task->space;
    task->space = index;
    linux_space_activate(fresh);
    drop_space(old);
    /* Other threads of the process end (exec keeps only the caller). */
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++)
        if (i != current && tasks[i].state && tasks[i].state != ZOMBIE && tasks[i].state != DEAD &&
            tasks[i].tgid == task->tgid) {
            if (tasks[i].space != index) drop_space(tasks[i].space);
            drop_files(tasks[i].files); drop_handlers(tasks[i].handlers);
            tasks[i].state = tasks[i].pid == task->tgid ? DEAD : UNUSED;
        }
    if (task->pid != task->tgid) {   /* the caller becomes the process */
        Task *leader = process_leader(task->tgid);
        if (leader && leader != task) leader->state = UNUSED;
        task->pid = task->tgid;
    }
    /* Handlers go back to default (ignored ones stay), shared tables are left. */
    SignalAction *own = handlers[task->handlers];
    if (handler_refs[task->handlers] > 1) {
        unsigned int fresh_table = take(handler_refs);
        memcpy(handlers[fresh_table], own, sizeof(handlers[0]));
        handler_refs[task->handlers]--;
        task->handlers = fresh_table;
        own = handlers[fresh_table];
    }
    for (unsigned int sig = 1; sig < SIGNALS; sig++)
        if (own[sig].handler != 1) memset(&own[sig], 0, sizeof(own[sig]));
    task->alt_stack = task->alt_size = 0; task->alt_flags = 2;
    wake_vfork_parent(task);
}

static int matches(const Task *parent, const Task *child, int pid)
{
    if (!child->state || child->state == DEAD || child->pid != child->tgid || child->parent != parent->tgid) return 0;
    if (pid > 0) return child->pid == pid;
    if (pid == 0) return child->pgid == parent->pgid;
    if (pid < -1) return child->pgid == -pid;
    return 1;
}
static void save_current(LinuxTrapFrame *frame)
{
    Task *task = &tasks[current];
    task->frame = *frame;
    task->tls_descriptor = linux_tss_tls_get();
    __asm__ volatile("fxsave %0" : "=m"(task->fx_state) : : "memory");
    if (fs_getcwd(task->cwd, sizeof(task->cwd)) < 0) panic("cannot save task cwd");
}
static SignalSet deliverable(const Task *task) { return task->pending & ~task->blocked; }
/* Index of the lowest set bit (set must be nonzero). Two 32-bit halves: 64-bit __builtin_ctzll calls libgcc's __ctzdi2 on i386 with GCC 13. */
static unsigned int lowest_signal(SignalSet set)
{
    unsigned int low = (unsigned int)set;
    return low ? (unsigned int)__builtin_ctz(low) : 32u + (unsigned int)__builtin_ctz((unsigned int)(set >> 32));
}
/* Children of a process that ended (whole process: all its threads gone). */
static int process_alive(int tgid)
{
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++)
        if (tasks[i].tgid == tgid && tasks[i].state && tasks[i].state != ZOMBIE && tasks[i].state != DEAD) return 1;
    return 0;
}
static Task *process_leader(int tgid)
{
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++)
        if (tasks[i].state && tasks[i].pid == tgid) return &tasks[i];
    return 0;
}
static void copy_rusage(const LinuxSpace *space, unsigned int address)
{
    static const unsigned char zero[72];
    if (address) linux_space_write(space, address, zero, sizeof(zero));
}
/* waitid's siginfo_t: SIGCHLD, the child's pid and how it ended. */
static void write_siginfo(LinuxSpace *space, unsigned int address, const Task *child)
{
    unsigned int info[8] = {17, 0, 0, (unsigned int)child->pid, 0, 0, 0, 0};
    if (!address) return;
    if (child->status & 0x7f) { info[2] = child->status & 0x80 ? 3 : 2; info[5] = (unsigned int)child->status & 0x7f; }
    else { info[2] = 1; info[5] = ((unsigned int)child->status >> 8) & 255; }
    linux_space_write(space, address, info, sizeof(info));
}
static void wake_waiters(void)
{
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) {
        Task *parent = &tasks[i];
        if (parent->state != WAITING) continue;
        for (unsigned int j = 0; j < LINUX_TASK_LIMIT; j++) {
            Task *child = &tasks[j];
            if (child->state != ZOMBIE || !matches(parent, child, parent->wait_pid)) continue;
            if (parent->wait_status)
                linux_space_write(&spaces[parent->space], parent->wait_status, &child->status, 4);
            copy_rusage(&spaces[parent->space], parent->wait_rusage);
            write_siginfo(&spaces[parent->space], parent->wait_info, child);
            parent->frame.eax = parent->wait_info ? 0 : (unsigned int)child->pid;   /* waitid returns 0 */
            parent->state = READY;
            if (!(parent->wait_options & 0x01000000)) child->state = UNUSED;   /* WNOWAIT leaves it to be waited for */
            break;
        }
    }
}
static int runnable(unsigned int slot)
{
    const Task *task = &tasks[slot];
    int late = task->wake && irq_timer_active() && (int)(irq_ticks() - task->wake) >= 0;
    switch (task->state) {
    case READY: return 1;
    case IO_WAITING: return linux_io_ready(slot, task->files) || deliverable(task) != 0;
    case WAITING: return deliverable(task) != 0;
    case BLOCKED:
        if (task->kind == WAIT_VFORK) return task->woken;
        if (deliverable(task)) return 1;
        if (task->kind == WAIT_EVENT) return task->generation != generation || late;
        if (task->kind == WAIT_FUTEX) return task->woken || late;
        return late || !irq_timer_active();   /* WAIT_SLEEP: without a timer, at once */
    default: return 0;
    }
}
/* A waiting thread that gets the CPU again: the outcome of its wait. */
static int finish_wait(Task *task, unsigned int slot)
{
    int interrupted = deliverable(task) != 0;
    if (task->state == IO_WAITING) {
        if (interrupted && !linux_io_ready(slot, task->files)) {
            int sent = linux_io_cancel(slot);
            task->frame.eax = sent > 0 ? (unsigned int)sent : (unsigned int)-4;   /* EINTR */
            return 1;
        }
        linux_files_switch(task->files, slot);
        int result = linux_io_resume();
        if (result == LINUX_IO_WAIT) return 0;   /* a large write filled the pipe again */
        if (result == LINUX_IO_SIGPIPE) { task->pending |= 1ULL << 12; task->frame.eax = (unsigned int)-32; return 1; }
        task->frame.eax = (unsigned int)result;
        return 1;
    }
    if (task->state == WAITING) { task->frame.eax = (unsigned int)-4; return 1; }   /* EINTR */
    if (task->state != BLOCKED) return 1;
    if (task->suspended && !interrupted) { task->blocked = task->suspend_mask; task->suspended = 0; }
    switch (task->kind) {
    case WAIT_EVENT:
        if (interrupted) {
            unsigned int sig = lowest_signal(deliverable(task));
            if (task->restart && (handlers[task->handlers][sig].flags & SA_RESTART)) return 1;   /* runs again */
            task->frame.eip += 2;   /* past int 0x80 */
            task->frame.eax = (unsigned int)-4;
            return 1;
        }
        task->restarting = 1; task->restart_wake = task->wake;
        return 1;   /* the call runs again from the start */
    case WAIT_FUTEX: task->frame.eax = task->woken ? 0 : interrupted ? (unsigned int)-4 : (unsigned int)-110; return 1;
    case WAIT_SLEEP: task->frame.eax = interrupted && task->wake && (int)(irq_ticks() - task->wake) < 0 ? (unsigned int)-4 : 0; return 1;
    default: return 1;   /* vfork: the child's pid stays in eax */
    }
}
static int idle_waits(void)
{
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) {
        const Task *task = &tasks[i];
        if (task->state == BLOCKED && (task->kind == WAIT_EVENT || task->wake)) return 1;
        if (task->state == BLOCKED && task->kind == WAIT_SLEEP) return 1;
    }
    return 0;
}
static void schedule(LinuxTrapFrame *frame)
{
    charge();
    for (;;) {
        wake_waiters();
        unsigned int start = current;
        for (unsigned int step = 1; step <= LINUX_TASK_LIMIT; step++) {
            unsigned int slot = (start + step) % LINUX_TASK_LIMIT;
            Task *task = &tasks[slot];
            if (!runnable(slot)) continue;
            linux_space_activate(&spaces[task->space]);
            linux_tss_tls_set(task->tls_descriptor);
            __asm__ volatile("fxrstor %0" : : "m"(task->fx_state) : "memory");
            if (fs_cd(task->cwd)) panic("cannot restore task cwd");
            current = slot;
            linux_files_switch(task->files, slot);
            if (!finish_wait(task, slot)) continue;
            task->state = RUNNING; task->wake = 0; task->kind = 0;
            slice_start = irq_ticks();
            *frame = task->frame;
            linux_task_return(frame);
            return;
        }
        /* Everyone waits: for the terminal, a timeout or the next tick. */
        if (!idle_waits() || !irq_timer_active()) {
            int pending = 0;
            for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) if (tasks[i].state == BLOCKED && tasks[i].kind == WAIT_SLEEP) pending = 1;
            if (!pending) break;
        }
        irq_idle();
        charged_at = irq_ticks();
        if (linux_dsp_active()) linux_io_event();   /* the card keeps playing: its writers check again */
        int hit = keyboard_interrupt(!linux_input_keyboard_open());   /* a game gets its Ctrl+C */
        if (hit == 2) linux_task_interrupt();
        if (hit == 1) linux_tty_control_c();
        linux_tty_pump();
        linux_input_pump();
        linux_net_poll();
    }
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) {
        if (tasks[i].state == IO_WAITING || tasks[i].state == WAITING || tasks[i].state == BLOCKED) {
            println(RED, tr("Linux processes blocked with no runnable peer"));
            for (unsigned int k = 0; k < LINUX_TASK_LIMIT; k++) {   /* who waits for what, on port 0xE9 */
                if (!tasks[k].state) continue;
                char text[48] = "[task pid ____ state _ kind _ parent ____]\n";
                int values[4] = {tasks[k].pid, tasks[k].state, (int)tasks[k].kind, tasks[k].parent};
                int at[4] = {10, 21, 28, 37}, width[4] = {4, 1, 1, 4};
                for (int v = 0; v < 4; v++)
                    for (int d = width[v] - 1, x = values[v]; d >= 0; d--, x /= 10) text[at[v] + d] = (char)('0' + x % 10);
                for (const char *q = text; *q; q++) __asm__ volatile("outb %0, %1" : : "a"(*q), "Nd"((unsigned short)0xe9));
                extern void linux_io_debug(unsigned int slot, unsigned int table);
                if (tasks[k].state == IO_WAITING) linux_io_debug(k, tasks[k].files);
            }
            root_status = 125;
            break;
        }
    }
    /* No runnable threads remain. The synchronous launch returns to Bssh. */
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) if (file_refs[i]) { file_refs[i] = 0; linux_files_exit(i); }
    linux_leave_user(root_status);
}
/* Ctrl+Alt+Backspace: every process of the launch ends, the shell sees 130. */
void linux_task_interrupt(void)
{
    println(WHITE, "^C");
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) {
        tasks[i].state = UNUSED;
        if (file_refs[i]) { file_refs[i] = 0; linux_files_exit(i); }
    }
    linux_leave_user(128 + 2);
}

void linux_io_event(void) { generation++; }
static void send_signal(Task *task, int sig)
{
    if (!task || sig <= 0 || sig >= SIGNALS) return;
    task->pending |= 1ULL << (sig - 1);
    if (sig == 9 || sig == 18) task->pending &= ~(1ULL << 18 | 1ULL << 19 | 1ULL << 20 | 1ULL << 21);   /* KILL, CONT clear stops */
}
/* A signal for a process: the first of its threads that does not block it. */
static void signal_process(int tgid, int sig)
{
    Task *chosen = 0;
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) {
        Task *task = &tasks[i];
        if (!task->state || task->state == ZOMBIE || task->state == DEAD || task->tgid != tgid) continue;
        if (!chosen || (!(task->blocked & (1ULL << (sig - 1))) && (chosen->blocked & (1ULL << (sig - 1))))) chosen = task;
    }
    send_signal(chosen, sig);
}
void linux_signal_group(int pgid, int sig)
{
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++)
        if (tasks[i].state && tasks[i].state != ZOMBIE && tasks[i].state != DEAD &&
            tasks[i].pid == tasks[i].tgid && tasks[i].pgid == pgid)
            signal_process(tasks[i].tgid, sig);
}
unsigned int linux_signal_handler(unsigned int sig)
{
    return sig && sig < SIGNALS ? handlers[tasks[current].handlers][sig].handler : 0;
}
int linux_signal_pending(void) { return deliverable(&tasks[current]) != 0; }

/* A process ends with status (exit code << 8, or a signal number). */
static void end_process(int tgid, int status)
{
    Task *leader = process_leader(tgid);
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) {
        Task *task = &tasks[i];
        if (task->tgid != tgid || !task->state || task->state == ZOMBIE || task->state == DEAD) continue;
        drop_files(task->files); task->files = LINUX_TASK_LIMIT;
        drop_space(task->space); task->space = LINUX_TASK_LIMIT;
        drop_handlers(task->handlers); task->handlers = LINUX_TASK_LIMIT;
        wake_vfork_parent(task);
        if (task->pid != tgid) task->state = UNUSED;
    }
    if (!leader) return;
    leader->status = status; leader->state = ZOMBIE;
    if (tgid == root_pid) root_status = status & 127 ? 128 + (status & 127) : status >> 8;
    /* Reparent its children to this launch's first process while it lives. */
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++)
        if (tasks[i].state && tasks[i].parent == tgid)
            tasks[i].parent = process_alive(root_pid) ? root_pid : 0;
    Task *parent = process_leader(leader->parent);
    if (parent && parent->state != ZOMBIE && leader->exit_signal) {
        unsigned int handler = handlers[parent->handlers][leader->exit_signal].handler;
        if (!(leader->exit_signal == 17 && handler == 0)) signal_process(parent->tgid, leader->exit_signal);
        if (leader->exit_signal == 17 && handler == 1) leader->state = UNUSED;   /* SIGCHLD ignored: no zombie */
    }
    if (!leader->parent) leader->state = UNUSED;
    linux_io_event();
}
static void clear_child_tid(Task *task)
{
    if (!task->clear_tid || task->space >= LINUX_TASK_LIMIT) return;
    static const unsigned int zero;
    LinuxSpace *space = &spaces[task->space];
    if (linux_space_write(space, task->clear_tid, &zero, 4)) return;
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++)   /* futex wake for pthread_join */
        if (tasks[i].state == BLOCKED && tasks[i].kind == WAIT_FUTEX && tasks[i].futex_space == task->space &&
            tasks[i].futex_address == task->clear_tid) tasks[i].woken = 1;
}
static void exit_thread(LinuxTrapFrame *frame, int status, int group)
{
    Task *task = &tasks[current];
    clear_child_tid(task);
    int others = 0;
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++)
        if (i != current && tasks[i].tgid == task->tgid && tasks[i].state && tasks[i].state != ZOMBIE && tasks[i].state != DEAD) others = 1;
    if (group || !others) end_process(task->tgid, status);
    else {
        drop_files(task->files); drop_space(task->space); drop_handlers(task->handlers);
        task->files = task->space = task->handlers = LINUX_TASK_LIMIT;
        /* A leader stays (not reapable) until the last thread ends the process. */
        task->state = task->pid == task->tgid ? DEAD : UNUSED;
        task->status = status;
    }
    schedule(frame);
}

/* Default actions: 0 terminate, 1 ignore, 2 stop (ignored here). */
static int default_action(unsigned int sig)
{
    if (sig == 17 || sig == 23 || sig == 28 || sig == 18) return 1;   /* CHLD, URG, WINCH, CONT */
    if (sig >= 19 && sig <= 22) return 2;   /* STOP, TSTP, TTIN, TTOU */
    return 0;
}
/* i386 signal frames: sigcontext as Linux lays it out, then our FPU copy. */
typedef struct {
    unsigned int gs, fs, es, ds, edi, esi, ebp, esp, ebx, edx, ecx, eax;
    unsigned int trapno, err, eip, cs, eflags, esp_at_signal, ss, fpstate, oldmask, cr2;
} SigContext;
_Static_assert(sizeof(SigContext) == 88, "i386 sigcontext");
typedef struct {
    unsigned int pretcode, sig, info, context;
    unsigned int siginfo[32];
    unsigned int uc_flags, uc_link, ss_sp, ss_flags, ss_size;
    SigContext mcontext;
    unsigned int sigmask[2];
    unsigned char retcode[8];
} RtFrame;
typedef struct {
    unsigned int pretcode, sig;
    SigContext context;
    unsigned int extramask;
    unsigned char retcode[8];
} PlainFrame;
static void fill_context(SigContext *c, const LinuxTrapFrame *f, unsigned int fpstate, unsigned int mask)
{
    memset(c, 0, sizeof(*c));
    c->gs = f->gs; c->fs = f->fs; c->es = f->es; c->ds = f->ds;
    c->edi = f->edi; c->esi = f->esi; c->ebp = f->ebp; c->esp = f->user_esp;
    c->ebx = f->ebx; c->edx = f->edx; c->ecx = f->ecx; c->eax = f->eax;
    c->eip = f->eip; c->cs = f->cs; c->eflags = f->eflags; c->esp_at_signal = f->user_esp; c->ss = f->ss;
    c->fpstate = fpstate; c->oldmask = mask;
}
static unsigned int user_selector(unsigned int value, unsigned int fallback)
{
    value &= 0xffff;
    return value == 0x23 || value == 0x33 || value == 0x1b || value == 0 ? value : fallback;
}
/* sigreturn/rt_sigreturn: registers, mask and FPU as the frame says. */
static int restore_context(LinuxTrapFrame *f, unsigned int address, unsigned int mask_address)
{
    if (!linux_user_range(address, sizeof(SigContext))) return -14;
    SigContext c;
    memcpy(&c, (const void *)(uintptr_t)address, sizeof(c));
    f->gs = user_selector(c.gs, 0); f->fs = user_selector(c.fs, 0);
    f->es = 0x23; f->ds = 0x23; f->cs = 0x1b; f->ss = 0x23;
    f->edi = c.edi; f->esi = c.esi; f->ebp = c.ebp; f->user_esp = c.esp;
    f->ebx = c.ebx; f->edx = c.edx; f->ecx = c.ecx; f->eax = c.eax; f->eip = c.eip;
    f->eflags = (f->eflags & ~0x40dd5U) | (c.eflags & 0x40dd5U) | 0x200U;
    if (c.fpstate && !(c.fpstate & 15) && linux_user_range(c.fpstate, 512))
        __asm__ volatile("fxrstor (%0)" : : "r"(c.fpstate) : "memory");
    Task *task = &tasks[current];
    if (linux_user_range(mask_address, 8)) {
        memcpy(&task->blocked, (const void *)(uintptr_t)mask_address, 8);
        task->blocked &= ~(1ULL << 8 | 1ULL << 18);   /* KILL, STOP */
    }
    return 0;
}
static void deliver(LinuxTrapFrame *frame, Task *task, unsigned int sig)
{
    SignalAction *action = &handlers[task->handlers][sig];
    unsigned int handler = action->handler;
    if (handler == 1 || (handler == 0 && default_action(sig))) return;
    if (handler == 0) { exit_thread(frame, (int)sig, 1); return; }
    unsigned int sp = frame->user_esp;
    if ((action->flags & SA_ONSTACK) && task->alt_size && !(task->alt_flags & 2) &&
        !(sp > task->alt_stack && sp <= task->alt_stack + task->alt_size))
        sp = task->alt_stack + task->alt_size;
    sp = (sp - 512) & ~63U;
    unsigned int fpstate = sp;
    static unsigned char fx[512] __attribute__((aligned(16)));
    __asm__ volatile("fxsave %0" : "=m"(fx) : : "memory");
    unsigned int mask[2]; memcpy(mask, task->suspended ? &task->suspend_mask : &task->blocked, 8);
    task->suspended = 0;   /* sigreturn brings back the mask from before sigsuspend */
    int failed = linux_space_write(&spaces[task->space], fpstate, fx, sizeof(fx));
    unsigned int base;
    if (action->flags & SA_SIGINFO) {
        RtFrame rt;
        memset(&rt, 0, sizeof(rt));
        base = ((sp - sizeof(rt)) & ~15U) - 4;   /* the handler sees esp+4 16-byte aligned */
        rt.pretcode = action->flags & SA_RESTORER ? action->restorer : base + __builtin_offsetof(RtFrame, retcode);
        rt.sig = sig; rt.info = base + __builtin_offsetof(RtFrame, siginfo);
        rt.context = base + __builtin_offsetof(RtFrame, uc_flags);
        rt.siginfo[0] = sig; rt.siginfo[2] = 0;   /* SI_USER */
        rt.ss_sp = task->alt_stack; rt.ss_size = task->alt_size; rt.ss_flags = task->alt_flags;
        fill_context(&rt.mcontext, frame, fpstate, mask[0]);
        rt.sigmask[0] = mask[0]; rt.sigmask[1] = mask[1];
        static const unsigned char code[8] = {0xb8, 173, 0, 0, 0, 0xcd, 0x80, 0x90};   /* mov $173,%eax; int $0x80 */
        memcpy(rt.retcode, code, 8);
        failed |= linux_space_write(&spaces[task->space], base, &rt, sizeof(rt));
        frame->edx = rt.info; frame->ecx = rt.context;
    } else {
        PlainFrame plain;
        memset(&plain, 0, sizeof(plain));
        base = ((sp - sizeof(plain)) & ~15U) - 4;
        plain.pretcode = action->flags & SA_RESTORER ? action->restorer : base + __builtin_offsetof(PlainFrame, retcode);
        plain.sig = sig;
        fill_context(&plain.context, frame, fpstate, mask[0]);
        plain.extramask = mask[1];
        static const unsigned char code[8] = {0x58, 0xb8, 119, 0, 0, 0, 0xcd, 0x80};   /* pop %eax; mov $119,%eax; int $0x80 */
        memcpy(plain.retcode, code, 8);
        failed |= linux_space_write(&spaces[task->space], base, &plain, sizeof(plain));
    }
    if (failed) { exit_thread(frame, 11, 1); return; }   /* no stack for the frame: SIGSEGV */
    frame->user_esp = base; frame->eip = handler; frame->eax = sig;
    frame->eflags &= ~0x500U;   /* TF, DF */
    frame->cs = 0x1b; frame->ss = frame->ds = frame->es = 0x23;
    task->blocked |= (unsigned long long)action->mask[1] << 32 | action->mask[0];
    if (!(action->flags & SA_NODEFER)) task->blocked |= 1ULL << (sig - 1);
    task->blocked &= ~(1ULL << 8 | 1ULL << 18);
    if (action->flags & SA_RESETHAND) { action->handler = 0; action->flags &= ~SA_SIGINFO; }
}
void linux_task_return(LinuxTrapFrame *frame)
{
    for (int rounds = 0; rounds < SIGNALS; rounds++) {
        Task *task = &tasks[current];
        SignalSet ready = deliverable(task);
        if (!ready) return;
        unsigned int sig = lowest_signal(ready) + 1;
        task->pending &= ~(1ULL << (sig - 1));
        unsigned int handler = handlers[task->handlers][sig].handler;
        deliver(frame, task, sig);
        if (handler > 1) return;   /* one handler frame at a time */
    }
}

/* The timer interrupted a thread in ring 3 (linux_int80.S): after its time
 * slice another ready thread gets the CPU. A system call is never
 * interrupted this way, so the kernel needs no locks. */
void linux_task_timer(LinuxTrapFrame *frame)
{
    irq_timer_ack();
    charge();
    static unsigned int audio_checked;   /* the sound card's buffer, as the kernel's timer refills it */
    if (irq_ticks() - audio_checked >= 10) {
        audio_checked = irq_ticks(); audio_update();
        if (linux_dsp_active()) linux_io_event();   /* the card played: a writer waiting in poll may go on */
    }
    if (irq_ticks() - keys_checked >= KEYS_MS) {
        keys_checked = irq_ticks();
        int hit = keyboard_interrupt(!linux_input_keyboard_open());   /* a game gets its Ctrl+C */
        if (hit == 2 || keyboard_take_stop()) linux_task_interrupt();
        if (hit == 1) linux_tty_control_c();
        linux_tty_pump();
        linux_input_pump();
        linux_net_poll();
    }
    if (deliverable(&tasks[current])) { linux_task_return(frame); return; }
    if (irq_ticks() - slice_start < SLICE_MS) return;
    slice_start = irq_ticks();
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) {
        if (i != current && runnable(i)) {
            save_current(frame);
            tasks[current].state = READY;
            schedule(frame);
            return;
        }
    }
}
int linux_task_count(void)
{
    int n = 0;
    if (!tasks) return 0;
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) if (tasks[i].state && tasks[i].state != DEAD) n++;
    return n;
}

enum { CLONE_VM = 0x100, CLONE_FS = 0x200, CLONE_FILES = 0x400, CLONE_SIGHAND = 0x800,
       CLONE_VFORK = 0x4000, CLONE_PARENT = 0x8000, CLONE_THREAD = 0x10000, CLONE_SETTLS = 0x80000,
       CLONE_PARENT_SETTID = 0x100000, CLONE_CHILD_CLEARTID = 0x200000, CLONE_CHILD_SETTID = 0x1000000 };
static int clone_task(LinuxTrapFrame *frame, unsigned int flags, unsigned int stack,
                      unsigned int parent_tid, unsigned int tls, unsigned int child_tid)
{
    unsigned int slot;
    for (slot = 0; slot < LINUX_TASK_LIMIT; slot++) if (!tasks[slot].state) break;
    if (slot == LINUX_TASK_LIMIT || next_pid == 0x7fffffff) return -11;
    if ((flags & CLONE_THREAD) && !(flags & CLONE_SIGHAND)) return -22;
    if ((flags & CLONE_SIGHAND) && !(flags & CLONE_VM)) return -22;
    unsigned long long descriptor = linux_tss_tls_get();
    if (flags & CLONE_SETTLS) {
        int error = linux_tss_descriptor(tls, &descriptor);
        if (error) return error;
    }
    unsigned int parent = current;
    Task *me = &tasks[parent], *task = &tasks[slot];
    memset(task, 0, sizeof(*task));
    task->start_ms = irq_ticks();
    if (flags & CLONE_VM) { task->space = me->space; space_refs[me->space]++; }
    else {
        task->space = take(space_refs);
        int error = linux_space_clone(&spaces[task->space], &spaces[me->space]);
        if (error) { space_refs[task->space] = 0; return error; }
    }
    if (flags & CLONE_FILES) { task->files = me->files; file_refs[me->files]++; }
    else { task->files = take(file_refs); linux_files_fork(me->files, task->files); }
    if (flags & CLONE_SIGHAND) { task->handlers = me->handlers; handler_refs[me->handlers]++; }
    else { task->handlers = take(handler_refs); memcpy(handlers[task->handlers], handlers[me->handlers], sizeof(handlers[0])); }
    int pid = next_pid++;
    task->pid = pid;
    task->tgid = flags & CLONE_THREAD ? me->tgid : pid;
    task->parent = flags & (CLONE_THREAD | CLONE_PARENT) ? me->parent : me->tgid;
    task->exit_signal = flags & CLONE_THREAD ? 0 : (int)(flags & 0xff);
    task->pgid = me->pgid; task->sid = me->sid;
    task->blocked = me->blocked;
    task->alt_flags = 2;
    if (flags & CLONE_CHILD_CLEARTID) task->clear_tid = child_tid;
    if (flags & CLONE_PARENT_SETTID) linux_space_write(&spaces[me->space], parent_tid, &pid, 4);
    if (flags & CLONE_CHILD_SETTID) linux_space_write(&spaces[task->space], child_tid, &pid, 4);
    save_current(frame);
    task->frame = *frame;
    task->frame.eax = 0;
    if (stack) task->frame.user_esp = stack;
    task->tls_descriptor = descriptor;
    memcpy(task->fx_state, me->fx_state, sizeof(task->fx_state));
    memcpy(task->cwd, me->cwd, sizeof(task->cwd));
    frame->eax = pid;
    if (flags & CLONE_VFORK) {
        /* The parent waits until the child runs another program or ends. */
        me->frame.eax = pid;
        me->state = BLOCKED; me->kind = WAIT_VFORK; me->vfork_child = pid; me->woken = 0;
        task->state = READY;
        schedule(frame);
        return pid;
    }
    if (flags & CLONE_THREAD) { task->state = READY; return pid; }
    /* A forked child runs first, in its copy; the parent continues later. */
    me->state = READY; me->frame.eax = pid;
    task->state = READY;
    schedule(frame);
    return pid;
}
static int wait_task(LinuxTrapFrame *frame, int pid, unsigned int status, unsigned int options, unsigned int rusage, unsigned int info)
{
    if (options & ~(1U | 2U | 8U | 0x01000000U | 0x40000000U | 0x80000000U | 0x20000000U)) return -22;
    if (status && !linux_user_range(status, 4)) return -14;
    if (rusage && !linux_user_range(rusage, 72)) return -14;
    if (info && !linux_user_range(info, 32)) return -14;
    Task *parent = &tasks[current];
    int children = 0;
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) {
        Task *child = &tasks[i];
        if (!matches(parent, child, pid)) continue;
        children = 1;
        if (child->state != ZOMBIE) continue;
        if (status) memcpy((void *)(uintptr_t)status, &child->status, 4);
        if (rusage) memset((void *)(uintptr_t)rusage, 0, 72);
        int result = child->pid;
        if (info) { write_siginfo(&spaces[parent->space], info, child); result = 0; }
        if (!(options & 0x01000000)) child->state = UNUSED;   /* WNOWAIT only looks */
        return info ? 0 : result;
    }
    if (!children) return -10;
    if (options & 1) {   /* WNOHANG: waitid reports "nothing" with a zeroed siginfo */
        if (info) { static const unsigned char zero[32]; linux_space_write(&spaces[parent->space], info, zero, sizeof(zero)); }
        return 0;
    }
    parent->wait_pid = pid; parent->wait_status = status; parent->wait_rusage = rusage;
    parent->wait_info = info; parent->wait_options = (int)options;
    save_current(frame); parent->state = WAITING;
    schedule(frame);
    return (int)frame->eax;
}
/* kill(pid, sig): a process, a group (0: the caller's, < -1), or everyone (-1). */
static int kill_task(int pid, int sig)
{
    if (sig < 0 || sig >= SIGNALS) return -22;
    int found = 0;
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) {
        Task *task = &tasks[i];
        if (!task->state || task->state == DEAD || task->pid != task->tgid) continue;
        int hit = pid > 0 ? task->pid == pid : pid == 0 ? task->pgid == tasks[current].pgid :
                  pid == -1 ? task->tgid != tasks[current].tgid : task->pgid == -pid;
        if (!hit) continue;
        found = 1;
        if (sig && task->state != ZOMBIE) signal_process(task->tgid, sig);
    }
    return found ? 0 : -3;   /* ESRCH */
}
static int thread_kill(int tgid, int tid, int sig)
{
    if (sig < 0 || sig >= SIGNALS) return -22;
    for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) {
        Task *task = &tasks[i];
        if (!task->state || task->state == ZOMBIE || task->state == DEAD || task->pid != tid) continue;
        if (tgid > 0 && task->tgid != tgid) continue;
        if (sig) send_signal(task, sig);
        return 0;
    }
    return -3;
}
static unsigned int deadline_after(unsigned int seconds, unsigned int nanoseconds)
{
    if (!irq_timer_active()) return 0;
    unsigned int ms = seconds > 86400U ? 86400000U : seconds * 1000U + (nanoseconds + 999999U) / 1000000U;
    unsigned int wake = irq_ticks() + ms;
    return wake ? wake : 1;
}
void linux_task_block(LinuxTrapFrame *frame, unsigned int deadline)
{
    Task *task = &tasks[current];
    save_current(frame);
    task->frame.eip -= 2;   /* the int 0x80 again */
    task->frame.eax = task->orig_eax;
    task->state = BLOCKED; task->kind = WAIT_EVENT; task->wake = deadline;
    task->generation = generation; task->restart = 1;
    schedule(frame);
}
static int futex(LinuxTrapFrame *frame, int time64)
{
    unsigned int address = frame->ebx, op = frame->ecx & 127, value = frame->edx;
    unsigned int timeout = frame->esi, address2 = frame->edi, value3 = frame->ebp;
    Task *me = &tasks[current];
    if ((address & 3U) || !linux_user_range(address, 4)) return -14;
    unsigned int *word = (unsigned int *)(uintptr_t)address;
    if (op == 0 || op == 9) {   /* WAIT, WAIT_BITSET */
        if (*word != value) return -11;   /* EAGAIN */
        unsigned int deadline = 0;
        if (timeout) {
            unsigned int words = time64 ? 4 : 2;
            if (!linux_user_range(timeout, words * 4)) return -14;
            const unsigned int *t = (const unsigned int *)(uintptr_t)timeout;
            unsigned int sec = t[0], nsec = t[time64 ? 2 : 1];
            if (op == 9) {   /* absolute: CLOCK_MONOTONIC (ms since boot) here */
                unsigned int now = irq_ticks(), at = sec * 1000U + nsec / 1000000U;
                if (frame->ecx & 256) at = now + 1;   /* CLOCK_REALTIME: not tracked; a short wait */
                deadline = irq_timer_active() ? ((int)(at - now) > 0 ? at : now + 1) : 0;
            } else deadline = deadline_after(sec, nsec);
            if (!irq_timer_active()) return -110;
        }
        save_current(frame);
        me->state = BLOCKED; me->kind = WAIT_FUTEX; me->woken = 0; me->wake = deadline;
        me->futex_space = me->space; me->futex_address = address;
        schedule(frame);
        return (int)frame->eax;
    }
    if (op == 1 || op == 10 || op == 3 || op == 4) {   /* WAKE, WAKE_BITSET, REQUEUE, CMP_REQUEUE */
        if (op == 4 && *word != value3) return -11;
        unsigned int woken = 0, moved = 0, limit = op >= 3 ? timeout : 0xffffffffU;
        for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) {
            Task *task = &tasks[i];
            if (task->state != BLOCKED || task->kind != WAIT_FUTEX || task->woken ||
                task->futex_space != me->space || task->futex_address != address) continue;
            if (woken < value) { task->woken = 1; woken++; }
            else if (op >= 3 && moved < limit) {
                if ((address2 & 3U) || !linux_user_range(address2, 4)) return -14;
                task->futex_address = address2; moved++;
            }
        }
        return (int)(woken + (op == 4 ? moved : 0));
    }
    if (op == 5) {   /* WAKE_OP */
        if ((address2 & 3U) || !linux_user_range(address2, 4)) return -14;
        unsigned int *word2 = (unsigned int *)(uintptr_t)address2;
        unsigned int encoded = value3, kind = (encoded >> 28) & 7, cmp = (encoded >> 24) & 15;
        unsigned int oparg = (encoded >> 12) & 0xfff, cmparg = encoded & 0xfff;
        if (encoded & 0x80000000U) oparg = 1U << (oparg & 31);
        unsigned int old = *word2;
        *word2 = kind == 0 ? oparg : kind == 1 ? old + oparg : kind == 2 ? old | oparg :
                 kind == 3 ? old & ~oparg : old ^ oparg;
        int hit = cmp == 0 ? old == cmparg : cmp == 1 ? old != cmparg : cmp == 2 ? (int)old < (int)cmparg :
                  cmp == 3 ? (int)old <= (int)cmparg : cmp == 4 ? (int)old > (int)cmparg : (int)old >= (int)cmparg;
        unsigned int woken = 0;
        for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) {
            Task *task = &tasks[i];
            if (task->state != BLOCKED || task->kind != WAIT_FUTEX || task->woken || task->futex_space != me->space) continue;
            if (task->futex_address == address && woken < value) { task->woken = 1; woken++; }
            else if (hit && task->futex_address == address2 && woken < value + timeout) { task->woken = 1; woken++; }
        }
        return (int)woken;
    }
    return -38;
}
/* nanosleep, or clock_nanosleep: absolute (TIMER_ABSTIME, flags 1) on a
 * clock: the monotonic ones count irq_ticks() ms, REALTIME the date. */
static int sleep_for(LinuxTrapFrame *frame, unsigned int request, unsigned int remain, int time64)
{
    return sleep_on(frame, 1, 0, request, remain, time64);
}
static int sleep_on(LinuxTrapFrame *frame, unsigned int clock, unsigned int flags, unsigned int request,
                    unsigned int remain, int time64)
{
    unsigned int words = time64 ? 4 : 2;
    if (!linux_user_range(request, words * 4)) return -14;
    const unsigned int *t = (const unsigned int *)(uintptr_t)request;
    unsigned int sec = t[0], nsec = t[time64 ? 2 : 1];
    if (nsec >= 1000000000U) return -22;
    if (remain && !(flags & 1)) { if (!linux_user_range(remain, words * 4)) return -14; memset((void *)(uintptr_t)remain, 0, (int)words * 4); }
    if (!irq_timer_active()) return 0;
    unsigned int wake;
    if (flags & 1) {   /* until a time on the clock */
        unsigned long long target = (unsigned long long)sec * 1000ULL + (nsec + 999999U) / 1000000U, now = irq_ticks();
        if (clock == 0 || clock == 5 || clock == 8) {   /* REALTIME: the date in ms */
            extern void rtc_unix_time_ms(unsigned int *seconds, unsigned int *milliseconds);
            unsigned int date, ms;
            rtc_unix_time_ms(&date, &ms);
            if (!date) { date = 1790000000U + irq_ticks() / 1000; ms = irq_ticks() % 1000; }
            now = (unsigned long long)date * 1000ULL + ms;
        }
        if (target <= now) return 0;
        unsigned long long left = target - now;
        if (left > 86400000ULL) left = 86400000ULL;
        wake = irq_ticks() + (unsigned int)left;
        if (!wake) wake = 1;
    } else wake = deadline_after(sec, nsec);
    Task *me = &tasks[current];
    save_current(frame);
    me->state = BLOCKED; me->kind = WAIT_SLEEP; me->wake = wake;
    schedule(frame);
    return (int)frame->eax;
}

int linux_signal_action(unsigned int sig, unsigned int action, unsigned int old, unsigned int size)
{
    if (!sig || sig >= SIGNALS || size != 8) return -22;
    SignalAction *slot = &handlers[tasks[current].handlers][sig];
    if (old) {
        if (!linux_user_range(old, 20)) return -14;
        memcpy((void *)(uintptr_t)old, slot, 20);
    }
    if (action) {
        if (!linux_user_range(action, 20)) return -14;
        if (sig == 9 || sig == 19) return -22;
        memcpy(slot, (const void *)(uintptr_t)action, 20);
        if (slot->handler == 1)
            for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++)   /* ignoring drops what waits */
                if (tasks[i].tgid == tasks[current].tgid) tasks[i].pending &= ~(1ULL << (sig - 1));
    }
    return 0;
}
int linux_signal_mask(unsigned int how, unsigned int set, unsigned int old, unsigned int size)
{
    if (size != 8) return -22;
    Task *task = &tasks[current];
    if (old) {
        if (!linux_user_range(old, 8)) return -14;
        memcpy((void *)(uintptr_t)old, &task->blocked, 8);
    }
    if (set) {
        if (!linux_user_range(set, 8)) return -14;
        if (how > 2) return -22;
        SignalSet value;
        memcpy(&value, (const void *)(uintptr_t)set, 8);
        if (how == 0) task->blocked |= value;
        else if (how == 1) task->blocked &= ~value;
        else task->blocked = value;
        task->blocked &= ~(1ULL << 8 | 1ULL << 18);   /* SIGKILL, SIGSTOP */
    }
    return 0;
}

/* An absolute deadline ms from now; a system call run again after a wait
 * keeps the deadline it had (poll's timeout does not start over). */
unsigned int linux_task_deadline(unsigned int ms)
{
    Task *me = &tasks[current];
    if (me->restart_wake) return me->restart_wake;
    if (!irq_timer_active()) return 0;
    unsigned int wake = irq_ticks() + ms;
    return wake ? wake : 1;
}
int linux_task_expired(unsigned int deadline)
{
    return deadline && irq_timer_active() && (int)(irq_ticks() - deadline) >= 0;
}
int linux_task_syscall(LinuxTrapFrame *frame)
{
    Task *me = &tasks[current];
    me->orig_eax = frame->eax;
    if (!me->restarting) me->restart_wake = 0;
    me->restarting = 0;
    unsigned int a = frame->ebx, b = frame->ecx, c = frame->edx;
    switch (frame->eax) {
    case __NR_fork:
    case 190: {   /* fork, vfork */
        int result = clone_task(frame, frame->eax == 190 ? CLONE_VM | CLONE_VFORK | 17 : 17, 0, 0, 0, 0);
        if (result < 0) frame->eax = (unsigned int)result;
        return 1;
    }
    case 120: {   /* clone(flags, stack, parent_tid, tls, child_tid) */
        int result = clone_task(frame, a, b, c, frame->esi, frame->edi);
        if (result < 0) frame->eax = (unsigned int)result;
        return 1;
    }
    case __NR_waitpid: frame->eax = (unsigned int)wait_task(frame, (int)a, b, c, 0, 0); return 1;
    case 114: frame->eax = (unsigned int)wait_task(frame, (int)a, b, c, frame->esi, 0); return 1;   /* wait4 */
    case 284: {   /* waitid(idtype, id, siginfo, options, rusage) */
        if (a > 2 || !(frame->esi & 4) || !c || (a == 1 && !b)) { frame->eax = (unsigned int)-22; return 1; }   /* WEXITED and a siginfo are required */
        int pid = a == 0 ? -1 : a == 1 ? (int)b : b ? -(int)b : 0;   /* P_ALL, P_PID, P_PGID */
        frame->eax = (unsigned int)wait_task(frame, pid, 0, frame->esi & ~4U, frame->edi, c);
        return 1;
    }
    case __NR_exit: exit_thread(frame, (int)(a & 255) << 8, 0); return 1;
    case __NR_exit_group: exit_thread(frame, (int)(a & 255) << 8, 1); return 1;
    case __NR_getpid: frame->eax = me->tgid; return 1;
    case 224: frame->eax = me->pid; return 1;   /* gettid */
    case __NR_getppid: frame->eax = me->parent; return 1;
    case 258: me->clear_tid = a; frame->eax = me->pid; return 1;   /* set_tid_address */
    case __NR_kill: frame->eax = (unsigned int)kill_task((int)a, (int)b); break;
    case 238: frame->eax = (unsigned int)thread_kill(0, (int)a, (int)b); break;   /* tkill */
    case 270: frame->eax = (unsigned int)thread_kill((int)a, (int)b, (int)c); break;   /* tgkill */
    case 240: frame->eax = (unsigned int)futex(frame, 0); break;
    case 422: frame->eax = (unsigned int)futex(frame, 1); break;
    case __NR_nanosleep: frame->eax = (unsigned int)sleep_for(frame, a, b, 0); break;
    case 407: frame->eax = (unsigned int)sleep_on(frame, a, b, c, frame->esi, 1); break;   /* clock_nanosleep_time64 */
    case 267: frame->eax = (unsigned int)sleep_on(frame, a, b, c, frame->esi, 0); break;   /* clock_nanosleep */
    case __NR_sched_yield:
        frame->eax = 0; save_current(frame); me->state = READY;
        schedule(frame); return 1;
    case 29: {   /* pause */
        save_current(frame);
        me->frame.eax = (unsigned int)-4;
        me->state = BLOCKED; me->kind = WAIT_SLEEP; me->wake = 0x7fffffff + irq_ticks();
        schedule(frame); return 1;
    }
    case 179: {   /* rt_sigsuspend(mask, size) */
        if (b != 8 || !linux_user_range(a, 8)) { frame->eax = (unsigned int)-22; return 1; }
        me->suspend_mask = me->blocked; me->suspended = 1;
        memcpy(&me->blocked, (const void *)(uintptr_t)a, 8);
        me->blocked &= ~(1ULL << 8 | 1ULL << 18);
        save_current(frame);
        me->frame.eax = (unsigned int)-4;
        me->state = BLOCKED; me->kind = WAIT_SLEEP; me->wake = 0x7fffffff + irq_ticks();
        schedule(frame);
        return 1;
    }
    case 119: {   /* sigreturn: esp points at the sigcontext (sig was popped) */
        unsigned int context = frame->user_esp;
        if (restore_context(frame, context, context + sizeof(SigContext)) < 0) { exit_thread(frame, 11, 1); return 1; }
        unsigned int high = 0;
        if (linux_user_range(context + sizeof(SigContext), 4)) memcpy(&high, (const void *)(uintptr_t)(context + sizeof(SigContext)), 4);
        unsigned int low = 0; memcpy(&low, (const void *)(uintptr_t)(context + __builtin_offsetof(SigContext, oldmask)), 4);
        me->blocked = ((unsigned long long)high << 32 | low) & ~(1ULL << 8 | 1ULL << 18);
        linux_task_return(frame);
        return 1;
    }
    case 173: {   /* rt_sigreturn: esp points at sig (pretcode was popped) */
        unsigned int base = frame->user_esp - 4;
        unsigned int context = base + __builtin_offsetof(RtFrame, mcontext);
        if (restore_context(frame, context, base + __builtin_offsetof(RtFrame, sigmask)) < 0) { exit_thread(frame, 11, 1); return 1; }
        linux_task_return(frame);
        return 1;
    }
    case 186: {   /* sigaltstack(new, old) */
        if (b) {
            if (!linux_user_range(b, 12)) { frame->eax = (unsigned int)-14; return 1; }
            unsigned int *old = (unsigned int *)(uintptr_t)b;
            old[0] = me->alt_stack; old[1] = me->alt_size ? me->alt_flags : 2; old[2] = me->alt_size;
        }
        if (a) {
            if (!linux_user_range(a, 12)) { frame->eax = (unsigned int)-14; return 1; }
            const unsigned int *set = (const unsigned int *)(uintptr_t)a;
            if (set[1] & 2) { me->alt_stack = me->alt_size = 0; me->alt_flags = 2; }
            else { me->alt_stack = set[0]; me->alt_size = set[2]; me->alt_flags = 0; }
        }
        frame->eax = 0; return 1;
    }
    case 176: {   /* rt_sigpending */
        if (b != 8 || !linux_user_range(a, 8)) { frame->eax = (unsigned int)-22; return 1; }
        memcpy((void *)(uintptr_t)a, &me->pending, 8);
        frame->eax = 0; return 1;
    }
    case 57: {   /* setpgid(pid, pgid) */
        int pid = a ? (int)a : me->tgid, pgid = b ? (int)b : pid;
        Task *target = process_leader(pid);
        if (!target || (target->tgid != me->tgid && target->parent != me->tgid)) { frame->eax = (unsigned int)-3; return 1; }
        for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) if (tasks[i].tgid == pid) tasks[i].pgid = pgid;
        frame->eax = 0; return 1;
    }
    case 132: {   /* getpgid */
        Task *target = a ? process_leader((int)a) : me;
        frame->eax = target ? (unsigned int)target->pgid : (unsigned int)-3; return 1;
    }
    case 65: frame->eax = me->pgid; return 1;   /* getpgrp */
    case 66:   /* setsid */
        if (me->pgid == me->tgid && me->tgid != 1) { frame->eax = (unsigned int)-1; return 1; }
        for (unsigned int i = 0; i < LINUX_TASK_LIMIT; i++) if (tasks[i].tgid == me->tgid) tasks[i].sid = tasks[i].pgid = me->tgid;
        frame->eax = me->tgid; return 1;
    case 147: {   /* getsid */
        Task *target = a ? process_leader((int)a) : me;
        frame->eax = target ? (unsigned int)target->sid : (unsigned int)-3; return 1;
    }
    default: return 0;
    }
    linux_task_return(frame);
    return 1;
}
extern unsigned int linux_fault_vector, linux_fault_error;
void linux_task_fault_from_regs(LinuxTrapFrame *frame)
{
    if (linux_fault_vector == 14) {
        unsigned long cr2;
        __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
        if (linux_memory_fault((unsigned int)cr2, linux_fault_error & 2)) return;   /* a page made on first touch */
    }
    extern int linux_trace;
    if (linux_trace) {
        static const char hex[] = "0123456789abcdef";
        char text[64] = "[fault vector xx eip xxxxxxxx cr2 xxxxxxxx]\n";
        unsigned long cr2; __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
        text[14] = hex[(linux_fault_vector >> 4) & 15]; text[15] = hex[linux_fault_vector & 15];
        for (int i = 0; i < 8; i++) { text[21 + i] = hex[(frame->eip >> (28 - 4 * i)) & 15]; text[34 + i] = hex[(cr2 >> (28 - 4 * i)) & 15]; }
        for (const char *q = text; *q; q++) __asm__ volatile("outb %0, %1" : : "a"(*q), "Nd"((unsigned short)0xe9));
    }
    int sig = linux_fault_vector == 0 || linux_fault_vector == 16 || linux_fault_vector == 19 ? 8 :
              linux_fault_vector == 6 ? 4 : linux_fault_vector == 3 || linux_fault_vector == 1 ? 5 : 11;
    Task *task = &tasks[current];
    unsigned int handler = handlers[task->handlers][sig].handler;
    /* A handler for SIGSEGV/SIGFPE/... runs once; a blocked or default one ends the process. */
    if (handler > 1 && !(task->blocked & (1ULL << (sig - 1)))) {
        task->pending |= 1ULL << (sig - 1);
        linux_task_return(frame);
        return;
    }
    exit_thread(frame, sig, 1);
}
void linux_task_io_result(LinuxTrapFrame *frame, int result)
{
    if (result == LINUX_IO_SIGPIPE) {
        frame->eax = (unsigned int)-32;   /* EPIPE, and SIGPIPE */
        send_signal(&tasks[current], 13);
        linux_task_return(frame);
        return;
    }
    save_current(frame);
    tasks[current].state = IO_WAITING;
    schedule(frame);
}
