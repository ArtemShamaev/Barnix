#include "linux_exec.h"
#include "linux_user.h"
#include "linux_task.h"
#include "linux_idt.h"
#include "linux_tss.h"
#include "linux_memory.h"
#include "linux_pages.h"
#include "elf_format.h"
#include "barnix.h"
#include "fs.h"
#include "permissions.h"
#include "memory.h"
#include "linux_limits.h"
#include "lang.h"
#include "keyboard.h"
#include "elf.h"
#include "linux_input.h"
#include "console_video.h"

void net_random(void *out, unsigned int length);
static void copy_text(char *out, const char *in, unsigned int capacity)
{
    unsigned int n = 0;
    while (in[n] && n + 1 < capacity) { out[n] = in[n]; n++; }
    out[n] = 0;
}
static void append_text(char *out, const char *in, unsigned int capacity)
{
    unsigned int n = strlen(out);
    if (n < capacity) copy_text(out + n, in, capacity - n);
}
/* Staging is kernel-owned: exec must finish reading every user pointer before
 * replacing the address space. Cooperative tasks share this staging area. */
enum { VECTOR_MAX = 256, STRING_MAX = 65536, EXEC_PATH_MAX = 256 };
/* Executable files can include sections that are not mapped into the 4 MiB
 * process window. Use extended RAM for staging when it is available. */
static unsigned char fallback_image[640 * 1024];
static unsigned char *image_buffer;
static unsigned int image_capacity;
static void release_large(void);
static int read_image(const char *path);
static int image_buffer_fit(unsigned int bytes);
static struct {
    ElfPlan plan, interp;
    char strings[STRING_MAX], path[EXEC_PATH_MAX], interp_path[EXEC_PATH_MAX];
    unsigned int offsets[VECTOR_MAX * 2], argc, envc, used;
    unsigned char phdrs[64 * 32];
} staged;
static int active;
static unsigned int pending_entry, pending_stack;
enum { STAGE_NATIVE = -1000 };   /* stage_program: a Barnix program (native ABI) */
/* /proc/PID/cmdline from the staged argv. */
static void publish_cmdline(void)
{
    static char line[512];
    unsigned int n = 0;
    for (unsigned int i = 0; i < staged.argc; i++) {
        const char *argument = staged.strings + staged.offsets[i];
        unsigned int length = strlen(argument) + 1;
        if (n + length > sizeof(line)) break;
        memcpy(line + n, argument, length); n += length;
    }
    linux_syscall_set_cmdline(line, n);
}

static int stage_string(unsigned int address, int user, unsigned int *offset)
{
    *offset = staged.used;
    for (;;) {
        if (staged.used == STRING_MAX) return -7; /* E2BIG */
        if (user && !linux_user_range(address, 1)) return -14;
        char ch = *(const char *)(uintptr_t)address++;
        staged.strings[staged.used++] = ch;
        if (!ch) return 0;
    }
}
static int stage_vector(unsigned int address, unsigned int offset, unsigned int *count)
{
    *count = 0;
    if (!address) return 0; /* Linux accepts NULL argv/envp. */
    for (;;) {
        if (!linux_user_range(address, 4)) return -14;
        unsigned int string;
        memcpy(&string, (const void *)(uintptr_t)address, 4);
        if (!string) return 0;
        if (*count == VECTOR_MAX) return -7;
        int error = stage_string(string, 1, &staged.offsets[offset + *count]);
        if (error) return error;
        (*count)++;
        address += 4;
    }
}
/* "#!interpreter [argument]": argv becomes interpreter, argument, the script
 * path, then the old argv without its first entry. image holds the script. */
static int stage_script(const unsigned char *image, unsigned int size)
{
    char line[EXEC_PATH_MAX];
    unsigned int n = 0, at = 2;
    while (at < size && image[at] != '\n' && n + 1 < sizeof(line)) line[n++] = (char)image[at++];
    if (at < size && image[at] != '\n' && n + 1 == sizeof(line)) return -8;
    line[n] = 0;
    char *interpreter = line, *argument = 0;
    while (*interpreter == ' ' || *interpreter == '\t') interpreter++;
    char *q = interpreter;
    while (*q && *q != ' ' && *q != '\t' && *q != '\r') q++;
    if (*q) {
        *q++ = 0;
        while (*q == ' ' || *q == '\t') q++;
        argument = q;
        char *e = argument + strlen(argument);
        while (e > argument && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) *--e = 0;
        if (!*argument) argument = 0;
    }
    if (!*interpreter) return -8;
    static char old_strings[STRING_MAX];
    static unsigned int old_offsets[VECTOR_MAX];
    unsigned int old_argc = staged.argc;
    memcpy(old_strings, staged.strings, staged.used);
    memcpy(old_offsets, staged.offsets, sizeof(old_offsets));
    static unsigned int env_offsets[VECTOR_MAX];
    memcpy(env_offsets, staged.offsets + VECTOR_MAX, sizeof(env_offsets));
    staged.used = 0; staged.argc = 0;
    const char *front[3] = {interpreter, argument, staged.path};
    for (unsigned int i = 0; i < 3; i++) {
        if (!front[i]) continue;
        if (staged.argc == VECTOR_MAX) return -7;
        int error = stage_string((unsigned int)(uintptr_t)front[i], 0, &staged.offsets[staged.argc++]);
        if (error) return error;
    }
    for (unsigned int i = 1; i < old_argc; i++) {
        if (staged.argc == VECTOR_MAX) return -7;
        int error = stage_string((unsigned int)(uintptr_t)(old_strings + old_offsets[i]), 0, &staged.offsets[staged.argc++]);
        if (error) return error;
    }
    for (unsigned int i = 0; i < staged.envc; i++) {
        int error = stage_string((unsigned int)(uintptr_t)(old_strings + env_offsets[i]), 0, &staged.offsets[VECTOR_MAX + i]);
        if (error) return error;
    }
    unsigned int length = strlen(interpreter);
    if (length >= sizeof(staged.path)) return -36;
    memcpy(staged.path, interpreter, length + 1);
    return 0;
}
/* The program at staged.path (read into image_buffer), scripts resolved:
 * its size, with staged.plan filled, or -errno. */
static int stage_program(int size)
{
    for (int depth = 0; ; depth++) {
        if (size < 0) return size == -13 ? -13 : -2;
        if (size >= 2 && image_buffer[0] == '#' && image_buffer[1] == '!') {
            if (depth == 4) return -40;   /* ELOOP */
            int error = stage_script(image_buffer, (unsigned int)size);
            if (error) return error;
            fs_executable_path(staged.path, sizeof(staged.path));
            error = fs_exec_check(staged.path);
            if (error) return error;
            size = read_image(staged.path);
            continue;
        }
        const char *problem = elf_validate(image_buffer, size, &staged.plan);
        if (!problem && staged.plan.legacy) return STAGE_NATIVE;
        if (problem) { print(RED, "Linux ELF: "); println(RED, problem); return -8; }
        if (staged.plan.low_top && memory_app_in_linux_window()) return -12;   /* see linux_run_image */
        return size;
    }
}
/* Segments of plan from image at bias: file bytes, then zeroes to memsz. */
static int load_segments(LinuxSpace *space, const void *image, const ElfPlan *plan, unsigned int bias)
{
    for (unsigned int i = 0; i < plan->count; i++) {
        const ElfSegment *s = &plan->segments[i];
        int error = linux_space_map(space, bias + s->address, s->memory_size,
                                    LINUX_PROT_READ | LINUX_PROT_WRITE | LINUX_PROT_EXEC, 1);
        if (error) return error;
        if (s->file_size && linux_space_write(space, bias + s->address,
                                              (const unsigned char *)image + s->offset, s->file_size))
            return -12;
    }
    return 0;
}
static unsigned int hardware_caps(void)
{
    unsigned int a = 1, b, c, d;
    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
    return d;
}
/* The staged program in a new address space: its segments, its interpreter
 * (ld.so) and a stack with argv, envp and auxv on top. On success *sp and
 * *entry are set; on failure nothing is left allocated. */
static int install_image(LinuxSpace *space, const void *image, unsigned int *stack, unsigned int *entry)
{
    const ElfPlan *plan = &staged.plan;
    int error = linux_space_create(space, plan->low_base, plan->low_top);
    if (error) return error;
    error = -12;
    unsigned int bias = 0;
    if (plan->dynamic) {
        unsigned int at = linux_space_find(space, plan->span, 0);
        if (!at) goto fail;
        bias = at - plan->first;
    }
    if (load_segments(space, image, plan, bias)) goto fail;
    unsigned int image_end = bias + plan->first + plan->span;
    unsigned int phdr = plan->phdr ? plan->phdr + bias : 0;
    if (!phdr) memcpy(staged.phdrs, (const unsigned char *)image + plan->phoff, plan->phnum * 32);
    space->heap_base = image_end >= LINUX_HIGH_BASE ? image_end : linux_space_find(space, 4096, 0);
    space->heap_break = space->heap_base;
    if (!space->heap_base ||
        linux_space_map(space, space->stack_top - LINUX_STACK_SIZE, LINUX_STACK_SIZE,
                        LINUX_PROT_READ | LINUX_PROT_WRITE, 0)) goto fail;
    unsigned int interp_base = 0, start = plan->entry + bias;
    if (plan->interp_size) {
        memcpy(staged.interp_path, (const char *)image + plan->interp_offset, plan->interp_size);
        int size = read_image(staged.interp_path);   /* image is not needed any more */
        if (size < 0) { error = -2; goto fail; }
        if (elf_validate(image_buffer, size, &staged.interp) || !staged.interp.dynamic ||
            staged.interp.interp_size) { error = -8; goto fail; }
        unsigned int at = linux_space_find(space, staged.interp.span, 1);
        if (!at) goto fail;
        interp_base = at - staged.interp.first;
        if (load_segments(space, image_buffer, &staged.interp, interp_base)) goto fail;
        start = staged.interp.entry + interp_base;
    }
    unsigned int sp = space->stack_top;
    sp -= staged.used;
    unsigned int strings = sp;
    if (linux_space_write(space, sp, staged.strings, staged.used)) goto fail;
    unsigned int path_size = strlen(staged.path) + 1;
    sp -= path_size;
    unsigned int execfn = sp;
    if (linux_space_write(space, sp, staged.path, path_size)) goto fail;
    sp -= 8;
    unsigned int platform = sp;
    if (linux_space_write(space, sp, "i686", 5)) goto fail;
    sp = (sp - 16) & ~15U;
    unsigned int random = sp;
    unsigned char bytes[16];
    net_random(bytes, sizeof(bytes));
    if (linux_space_write(space, sp, bytes, sizeof(bytes))) goto fail;
    if (!phdr) {
        sp = (sp - plan->phnum * 32) & ~3U;
        phdr = sp;
        if (linux_space_write(space, sp, staged.phdrs, plan->phnum * 32)) goto fail;
    }
    unsigned int uid = permissions_uid();
    unsigned int auxv[] = {
        3, phdr, 4, 32, 5, plan->phnum, 6, 4096, 7, interp_base, 8, 0,
        9, plan->entry + bias, 11, uid, 12, uid, 13, uid, 14, uid, 16, hardware_caps(),
        17, 100, 15, platform, 23, 0, 25, random, 26, 0, 51, 2048, 31, execfn, 0, 0
    };
    static unsigned int vector[3 + 2 * VECTOR_MAX + 64];
    unsigned int words = 0;
    vector[words++] = staged.argc;
    for (unsigned int i = 0; i < staged.argc; i++) vector[words++] = strings + staged.offsets[i];
    vector[words++] = 0;
    for (unsigned int i = 0; i < staged.envc; i++) vector[words++] = strings + staged.offsets[VECTOR_MAX + i];
    vector[words++] = 0;
    memcpy(vector + words, auxv, sizeof(auxv));
    words += sizeof(auxv) / sizeof(auxv[0]);
    sp = (sp - words * 4) & ~15U;
    if (linux_space_write(space, sp, vector, words * 4)) goto fail;
    *stack = sp; *entry = start;
    return 0;
fail:
    linux_space_destroy(space);
    return error;
}

/* Pages for a launch from the shell: most of free memory, given back after
 * it (release_large). Room stays for the exec buffer, grown in place. */
static void reserve_launch(void)
{
    linux_pages_spare();
    unsigned int available = memory_available(), margin = 2U * FS_MAX_EXECUTABLE_SIZE;
    /* Little RAM (256 MiB): processes come first, the room left (a third)
     * still holds fish or Python and a Barnix program's buffers. */
    if (available < margin + (96U << 20)) margin = available / 3;
    if (available < margin + (32U << 20)) return;   /* the low arena alone */
    unsigned int bytes = available - margin;
    if (bytes > 4U * LINUX_LARGE_ARENA_SIZE) bytes = 4U * LINUX_LARGE_ARENA_SIZE;
    linux_pages_reserve(bytes, 0);
}

/* The environment of a program started from the shell: the user's home
 * folder and name come from the Barnix account. */
static const char *const launch_environment[] = {
    "PATH=/usr/local/bin:/usr/bin:/bin:/usr/games", "TERM=linux", "LANG=C.UTF-8", "SHELL=/usr/bin/bssh", 0
};
static void user_environment(char *home, char *user, unsigned int capacity)
{
    const char *name = get_current_user();
    if (!name || !*name) name = "root";
    copy_text(user, "USER=", capacity); append_text(user, name, capacity);
    copy_text(home, "HOME=/home/", capacity); append_text(home, name, capacity);
    if (!fs_is_dir(home + 5)) copy_text(home, "HOME=/", capacity);
}
/* Whether an ELF needs a display: a library of graphical programs among its
 * DT_NEEDED (SDL, X11, OpenGL, GTK, Qt...). The shell then starts it
 * through x, which brings up the X server (brm installs both). */
static int needs_display(const unsigned char *image, unsigned int size)
{
    if (size < 52 || image[0] != 0x7f || image[1] != 'E' || image[4] != 1) return 0;
    unsigned int phoff = *(const unsigned int *)(image + 28), phnum = *(const unsigned short *)(image + 44);
    unsigned int dynamic = 0, dynamic_size = 0, strtab = 0;
    if (phnum > 64 || phoff > size || phnum * 32 > size - phoff) return 0;
    for (unsigned int i = 0; i < phnum; i++) {
        const unsigned int *ph = (const unsigned int *)(image + phoff + i * 32);
        if (ph[0] == 2) { dynamic = ph[1]; dynamic_size = ph[4]; }   /* PT_DYNAMIC */
    }
    if (!dynamic || dynamic > size || dynamic_size > size - dynamic) return 0;
    const unsigned int *dyn = (const unsigned int *)(image + dynamic);
    for (unsigned int i = 0; i + 1 < dynamic_size / 4 && dyn[i]; i += 2) if (dyn[i] == 5) strtab = dyn[i + 1];
    unsigned int strtab_offset = 0;   /* its virtual address in the file */
    for (unsigned int i = 0; i < phnum; i++) {
        const unsigned int *ph = (const unsigned int *)(image + phoff + i * 32);
        if (ph[0] == 1 && strtab >= ph[2] && strtab - ph[2] < ph[4]) strtab_offset = ph[1] + (strtab - ph[2]);
    }
    if (!strtab_offset || strtab_offset >= size) return 0;
    static const char *const graphical[] = {"libSDL", "libX11.", "libxcb.so", "libGL.", "libGLX", "libEGL",
        "libOpenGL", "libgtk-", "libQt5Gui", "libQt6Gui", "libglfw", "libsfml-graphics", "liballeg",
        "libwayland-client", "libgdk", "libfltk", "libwx_gtk", "libIrrlicht", "libraylib", 0};
    for (unsigned int i = 0; i + 1 < dynamic_size / 4 && dyn[i]; i += 2) {
        if (dyn[i] != 1 || dyn[i + 1] >= size - strtab_offset) continue;   /* DT_NEEDED */
        const char *name = (const char *)image + strtab_offset + dyn[i + 1];
        for (unsigned int k = 0; graphical[k]; k++)
            if (!strncmp(name, graphical[k], strlen(graphical[k]))) return 1;
    }
    return 0;
}
int linux_run_image(const void *image, unsigned int size, int argc,
                    const char *const *argv, int *status)
{
    if (active || !status || argc < 0 || argc > VECTOR_MAX || (argc && !argv)) return -22;
    if (argc && argc < VECTOR_MAX && needs_display(image, size) && fs_file_size("/usr/bin/x") >= 0) {
        static const char *with_x[VECTOR_MAX + 1];   /* x PROGRAM ARGUMENTS */
        with_x[0] = "/usr/bin/x";
        for (int i = 0; i < argc; i++) with_x[i + 1] = argv[i];
        with_x[argc + 1] = 0;
        return linux_run("/usr/bin/x", argc + 1, with_x, status);
    }
    if (linux_state_init()) { println(RED, tr("not enough memory for this program")); return -12; }
    char previous_cwd[4096];
    int error = fs_getcwd(previous_cwd, sizeof(previous_cwd));
    if (error < 0) return error;
    staged.argc = argc; staged.envc = staged.used = 0; staged.path[0] = 0;
    for (int i = 0; i < argc; i++) {
        if (!argv[i]) return -22;
        error = stage_string((unsigned int)(uintptr_t)argv[i], 0, &staged.offsets[i]);
        if (error) return error;
    }
    for (const char *const *e = launch_environment; *e; e++) {
        error = stage_string((unsigned int)(uintptr_t)*e, 0, &staged.offsets[VECTOR_MAX + staged.envc++]);
        if (error) return error;
    }
    static char home[96], user[64], logname[72];
    user_environment(home, user, 64);
    copy_text(logname, "LOGNAME=", sizeof(logname)); append_text(logname, user + 5, sizeof(logname));
    /* Debian's "pager" alternative is not set up: git and man ask PAGER. */
    const char *pager = fs_file_size("/usr/bin/less") >= 0 ? "PAGER=less" : "PAGER=cat";
    const char *account[4] = {home, user, logname, pager};
    for (unsigned int i = 0; i < 4; i++) {
        error = stage_string((unsigned int)(uintptr_t)account[i], 0, &staged.offsets[VECTOR_MAX + staged.envc++]);
        if (error) return error;
    }
    if (argc) {
        unsigned int n = strlen(argv[0]);
        if (n >= sizeof(staged.path)) n = sizeof(staged.path) - 1;
        memcpy(staged.path, argv[0], n); staged.path[n] = 0;
    }
    if (size >= 2 && ((const unsigned char *)image)[0] == '#' && ((const unsigned char *)image)[1] == '!') {
        if (!image_buffer) image_buffer_fit(sizeof(fallback_image));
        if (size > image_capacity) return -7;
        memcpy(image_buffer, image, size);
        fs_executable_path(staged.path, sizeof(staged.path));
        int staged_size = stage_program((int)size);
        if (staged_size < 0) return staged_size;
        image = image_buffer; size = (unsigned int)staged_size;
    } else {
        const char *elf_error = elf_validate(image, size, &staged.plan);
        if (elf_error) { print(RED, "Linux ELF: "); println(RED, elf_error); return -8; }
        if (staged.plan.legacy) return -8;
    }
    if (staged.plan.low_top && memory_app_in_linux_window()) {
        println(RED, tr("this Linux program is linked at a fixed address: run it from the shell, not from a program"));
        return -12;
    }
    /* Happy Gouse keeps its own reservation (linux_toolchain_prepare). */
    extern int linux_trace;
    if (fs_file_size("/linux-trace") >= 0) linux_trace = 1;   /* debugging: every system call on port 0xE9 */
    extern int linux_count;
    linux_count = fs_file_size("/linux-count") >= 0;   /* debugging: counts per process at the end */
    extern void linux_count_prepare(void);
    if (linux_count) linux_count_prepare();
    if (!linux_pages_kept()) reserve_launch();
    active = 1; pending_entry = 0;
    linux_syscall_reset();
    linux_task_init();
    linux_tss_init();
    linux_idt_init();
    linux_memory_begin();
    keyboard_take_stop();   /* a combination pressed before is not for this launch */
    unsigned int sp, entry;
    error = install_image(linux_task_space(), image, &sp, &entry);
    if (error) {
        linux_idt_restore();
        active = 0;
        release_large();
        if (error == -12) println(RED, tr("not enough memory for this program"));
        else if (error == -2) { print(RED, tr("program loader not found: ")); println(RED, staged.interp_path); }
        else println(RED, "Linux ELF: invalid program loader");
        return error;
    }
    linux_space_activate(linux_task_space());
    linux_syscall_set_exe(staged.path);
    publish_cmdline();
    *status = linux_enter_user(entry, sp);
    linux_memory_leave();
    linux_task_finish();
    extern void linux_count_report(void);
    linux_count_report();
    linux_input_reset();   /* keys to the shell again */
    linux_dsp_reset();     /* a stream left open stops */
    linux_screen_release();   /* a BIOS boot's text mode again */
    console_hold(0);       /* the text console back on the screen */
    linux_idt_restore();
    active = 0;
    release_large();   /* a shell program's memory goes back after it */
    if (fs_cd(previous_cwd)) return -5;
    return 0;
}

/* The exec buffer fits the program (GCC's cc1 is tens of MiB, most are small). */
static int image_kept;
static int image_buffer_fit(unsigned int bytes)
{
    if (image_buffer == fallback_image) { image_buffer = 0; image_capacity = 0; }
    void *block = image_buffer;
    int error = memory_kernel_fit(&block, &image_capacity, bytes);
    image_buffer = block;
    if (!image_buffer) { image_buffer = fallback_image; image_capacity = sizeof(fallback_image); }
    return error;
}
static void image_buffer_release(void)
{
    if (image_kept || !image_buffer || image_buffer == fallback_image) return;
    if (!memory_kernel_free(image_buffer, image_capacity)) { image_buffer = fallback_image; image_capacity = sizeof(fallback_image); }
}
static int read_image(const char *path)
{
    if (!image_buffer) image_buffer_fit(sizeof(fallback_image));
    int size = fs_load_executable(path, image_buffer, image_capacity);
    if (size == -5) {
        char full[256];
        unsigned int n = strlen(path);
        if (n >= sizeof(full)) return size;
        memcpy(full, path, n + 1);
        fs_executable_path(full, sizeof(full));
        int bytes = fs_file_size(full);
        if (bytes > (int)image_capacity && bytes <= (int)FS_MAX_EXECUTABLE_SIZE && !image_buffer_fit(bytes))
            size = fs_load_executable(path, image_buffer, image_capacity);
    }
    return size;
}
/* Newest first: whatever is on top of kernel memory goes back. */
static void release_large(void)
{
    for (int round = 0; round < 3; round++) {
        image_buffer_release();
        linux_pages_release();
    }
}
/* Everything GCC needs (exec buffer, pages for its processes),
 * taken before a native program such as Happy Gouse gets the rest of RAM:
 * its IDE and Prompt run the compiler later through ABI 13 run(). */
int linux_toolchain_prepare(int with_processes)
{
    /* Python alone needs no exec buffer (no processes); GCC runs cc1 */
    if (with_processes && (image_buffer_fit(FS_MAX_EXECUTABLE_SIZE) || image_buffer == fallback_image)) return -12;
    if (!linux_pages_kept() &&
        linux_pages_reserve(with_processes ? 4U * LINUX_LARGE_ARENA_SIZE : LINUX_LARGE_ARENA_SIZE, 1)) return -12;
    if (with_processes) image_kept = 1;
    return 0;
}
/* Gives the reservation back (a full-screen program such as BJVM runs
 * instead of Happy Gouse); Gouse takes it again when it starts. */
void linux_toolchain_release(void)
{
    linux_pages_keep(0);
    image_kept = 0;
    release_large();
}
int linux_run(const char *path, int argc, const char *const *argv, int *status)
{
    if (active) return -16;
    int size = read_image(path);
    if (size < 0) return size;
    return linux_run_image(image_buffer, size, argc, argv, status);
}

/* exec of a graphical program without a display (fish runs a game): x
 * PROGRAM ARGUMENTS instead, which brings up the X server first. */
static int restage_with_x(void)
{
    for (unsigned int i = 0; i < staged.envc; i++)
        if (!strncmp(staged.strings + staged.offsets[VECTOR_MAX + i], "DISPLAY=", 8)) return 0;
    if (staged.argc + 1 >= VECTOR_MAX || fs_file_size("/usr/bin/x") < 0 || !strcmp(staged.path, "/usr/bin/x")) return 0;
    static char old_strings[STRING_MAX];
    static unsigned int old_offsets[VECTOR_MAX * 2];
    unsigned int old_argc = staged.argc;
    memcpy(old_strings, staged.strings, staged.used);
    memcpy(old_offsets, staged.offsets, sizeof(old_offsets));
    staged.used = 0; staged.argc = 0;
    const char *front[2] = {"/usr/bin/x", staged.path};
    for (unsigned int i = 0; i < 2; i++)
        if (stage_string((unsigned int)(uintptr_t)front[i], 0, &staged.offsets[staged.argc++])) return -7;
    for (unsigned int i = 1; i < old_argc; i++)
        if (stage_string((unsigned int)(uintptr_t)(old_strings + old_offsets[i]), 0, &staged.offsets[staged.argc++])) return -7;
    for (unsigned int i = 0; i < staged.envc; i++)
        if (stage_string((unsigned int)(uintptr_t)(old_strings + old_offsets[VECTOR_MAX + i]), 0, &staged.offsets[VECTOR_MAX + i])) return -7;
    strcpy(staged.path, "/usr/bin/x");
    return 1;
}
/* exec of a Barnix program (fish runs brm): it runs now, while every
 * process waits, then the process becomes a small program that writes
 * what it printed (when standard output is not the terminal) and exits
 * with its status, so pipes and $status work as for a Linux program. */
static int run_native(LinuxSpace *fresh)
{
    static const char *argv[VECTOR_MAX + 1];
    for (unsigned int i = 0; i < staged.argc; i++) argv[i] = staged.strings + staged.offsets[i];
    argv[staged.argc] = 0;
    const char *output;
    unsigned int length;
    int status;
    linux_idt_restore();   /* the kernel's interrupts while it runs */
    int error = elf_run_for_linux(staged.path, (int)staged.argc, argv, !linux_files_terminal(1),
                                  &output, &length, &status);
    linux_idt_resume();
    if (error) {
        char note[] = "[barnix program from Linux: error -00]\n";
        note[35] = (char)('0' + (-error) / 10 % 10); note[36] = (char)('0' + (-error) % 10);
        for (const char *q = note; *q; q++) __asm__ volatile("outb %0, %1" : : "a"(*q), "Nd"((unsigned short)0xe9));
        return error == -16 ? -11 : error == -12 ? -12 : -8;
    }
    enum { CODE = LINUX_HIGH_BASE, DATA = LINUX_HIGH_BASE + 8192 };
    unsigned char code[] = {
        0xbe, 0, 0, 0, 0,              /* mov esi, DATA */
        0xbf, 0, 0, 0, 0,              /* mov edi, length */
        0x85, 0xff, 0x74, 0x1f,        /* again: test edi, edi; jz done */
        0xb8, 4, 0, 0, 0, 0xbb, 1, 0, 0, 0,   /* write(1, esi, edi) */
        0x89, 0xf1, 0x89, 0xfa, 0xcd, 0x80,
        0x83, 0xf8, 0xfc, 0x74, 0xe7,  /* EINTR: again */
        0x85, 0xc0, 0x7e, 0x06,        /* error or nothing written: done */
        0x01, 0xc6, 0x29, 0xc7, 0xeb, 0xdd,   /* esi += eax; edi -= eax; again */
        0xb8, 252, 0, 0, 0,            /* done: exit_group(status) */
        0xbb, 0, 0, 0, 0, 0xcd, 0x80, 0xeb, 0xfe
    };
    unsigned int data = DATA, code_status = (unsigned int)status & 255;
    memcpy(code + 1, &data, 4); memcpy(code + 6, &length, 4); memcpy(code + 51, &code_status, 4);
    error = linux_space_create(fresh, 0, 0);
    if (error) return error;
    if (linux_space_map(fresh, CODE, 8192 + length, LINUX_PROT_READ | LINUX_PROT_WRITE | LINUX_PROT_EXEC, 0) ||
        linux_space_write(fresh, CODE, code, sizeof(code)) ||
        (length && linux_space_write(fresh, DATA, output, length))) {
        linux_space_destroy(fresh);
        return -12;
    }
    fresh->heap_base = fresh->heap_break = (DATA + length + 4095U) & ~4095U;
    pending_entry = CODE; pending_stack = CODE + 8192 - 16;
    linux_task_exec_done(fresh);
    linux_tss_tls_set(0);
    linux_syscall_exec();
    linux_syscall_set_exe(staged.path);
    publish_cmdline();
    return 0;
}
int linux_execve(unsigned int path, unsigned int argv, unsigned int envp)
{
    if (!active) return -22;
    for (unsigned int i = 0;; i++, path++) {
        if (i == sizeof(staged.path)) return -36;
        if (!linux_user_range(path, 1)) return -14;
        staged.path[i] = *(const char *)(uintptr_t)path;
        if (!staged.path[i]) break;
    }
    staged.used = 0;
    int error = stage_vector(argv, 0, &staged.argc);
    if (error) return error;
    error = stage_vector(envp, VECTOR_MAX, &staged.envc);
    if (error) return error;
    /* Linux supplies an empty argv[0] for an empty argument list. */
    if (!staged.argc) {
        error = stage_string((unsigned int)(uintptr_t)"", 0, &staged.offsets[0]);
        if (error) return error;
        staged.argc = 1;
    }
    /* The executable staging allocation may have a physical address inside
     * the old process's virtual window. Read it with the old mapping disabled. */
    LinuxSpace *space = linux_task_space(), *fresh = linux_task_fresh_space();
    linux_memory_leave();
    fs_executable_path(staged.path, sizeof(staged.path));
    error = fs_exec_check(staged.path);
    if (error) goto restore_old_memory;
    int size = stage_program(read_image(staged.path));
    if (size == STAGE_NATIVE) {
        error = run_native(fresh);
        if (error) goto restore_old_memory;
        return 0;
    }
    if (size > 0 && needs_display(image_buffer, (unsigned int)size)) {
        int restaged = restage_with_x();
        if (restaged < 0) { error = restaged; goto restore_old_memory; }
        if (restaged) size = stage_program(read_image(staged.path));
    }
    if (size < 0) { error = size; goto restore_old_memory; }
    /* The new image is complete before the old one goes. */
    error = install_image(fresh, image_buffer, &pending_stack, &pending_entry);
    if (error) { pending_entry = 0; goto restore_old_memory; }
    linux_task_exec_done(fresh);   /* the old space goes unless a vfork parent shares it */
    linux_tss_tls_set(0);
    linux_syscall_exec();
    linux_syscall_set_exe(staged.path);
    publish_cmdline();
    return 0;
restore_old_memory:
    linux_space_activate(space);
    return error;
}

void linux_exec_apply(LinuxTrapFrame *frame)
{
    if (!pending_entry) return;
    /* Return from int 0x80 into the new program, never into the old call site.
     * The original linux_enter_user kernel continuation remains untouched. */
    memset(frame, 0, sizeof(*frame));
    frame->ds = frame->es = frame->fs = frame->gs = 0x23;
    frame->eip = pending_entry; frame->cs = 0x1b;
    frame->eflags = 0x202; frame->user_esp = pending_stack; frame->ss = 0x23;   /* IF: preemptible */
    pending_entry = 0;
}
