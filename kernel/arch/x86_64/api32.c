/* The 32-bit view of the BarnixAPI table for programs on the 64-bit kernel.
 * The kernel's table holds 64-bit function pointers; a program expects 4-byte
 * slots, so every slot becomes a thunk (compat.S) that calls the kernel
 * function. Calls that pass pointers to pointers or structs with pointers are
 * converted here. */
#include "api32.h"
#include "barnix.h"
#include "fs.h"
#include "audio.h"

#define THUNKS 96
extern uint64_t thunk_targets[THUNKS];
extern const char thunk_table[];
extern int elf_enter(unsigned int entry, unsigned int api, int argc, unsigned int argv, void *stack_top);

static uint32_t table32[THUNKS + 1];
static uint32_t argv32[66];

/* partition(argc, argv): argv is an array of 4-byte pointers. */
static int api32_partition(int argc, const uint32_t *args)
{
    const char *list[33];
    if (argc < 0 || argc > 32) return -1;
    for (int i = 0; i < argc; i++) list[i] = (const char *)(uintptr_t)args[i];
    list[argc] = 0;
    return fs_fdisk(argc, list);
}

/* The clip as the program lays it out: pointers are 4 bytes. */
typedef struct {
    uint32_t data, frames, rate;
    unsigned char channels, bits, loop, reserved;
    int volume, pan;
} Sound32;
static int api32_sound_play(const Sound32 *in)
{
    BarnixSound sound = {(const void *)(uintptr_t)in->data, in->frames, in->rate, in->channels, in->bits, in->loop, in->reserved, in->volume, in->pan};
    return audio_play(&sound);
}

extern void smp_parallel32(unsigned int job, unsigned int argument, unsigned int count);
/* parallel(job, argument, count): the job is a function of the program. */
static void api32_parallel(uint32_t job, uint32_t argument, unsigned int count) { smp_parallel32(job, argument, count); }

extern int elf_app_run(const char *path, int argc, const char *const *argv, char *output, unsigned int capacity, void *swap, int *status);
/* run(path, argc, argv, ...): argv is an array of 4-byte pointers. */
static int api32_run_program(const char *path, int argc, const uint32_t *args, char *output, unsigned int capacity, void *swap, int *status)
{
    const char *list[33];
    if (argc < 0 || argc > 31) return -1;
    for (int i = 0; i < argc; i++) list[i] = (const char *)(uintptr_t)args[i];
    list[argc] = 0;
    return elf_app_run(path, argc, list, output, capacity, swap, status);
}

int api32_run(unsigned int entry, BarnixAPI *api, int argc, const char *const *argv, void *stack_top)
{
    _Static_assert((sizeof(BarnixAPI) - sizeof(void *)) / sizeof(void *) <= THUNKS, "more API slots than thunks");
    api->partition = (int (*)(int, const char *const *))api32_partition;
    api->sound_play = (int (*)(const BarnixSound *))api32_sound_play;
    api->parallel = (void (*)(void (*)(void *, unsigned int), void *, unsigned int))api32_parallel;
    api->run = (int (*)(const char *, int, const char *const *, char *, unsigned int, void *, int *))api32_run_program;
    unsigned int slots = (sizeof(BarnixAPI) - sizeof(void *)) / sizeof(void *);
    const void *const *source = (const void *const *)((const char *)api + sizeof(void *));
    /* run() starts a program inside a program: the caller's tables come back afterwards */
    static uint32_t saved_table[16][THUNKS + 1];
    static uint64_t saved_targets[16][THUNKS];
    static int depth;
    int level = depth < 16 ? depth : 15;
    memcpy(saved_table[level], table32, sizeof(table32));
    memcpy(saved_targets[level], thunk_targets, sizeof(thunk_targets));
    depth++;
    table32[0] = api->version;
    for (unsigned int i = 0; i < slots; i++) {
        thunk_targets[i] = (uint64_t)(uintptr_t)source[i];
        table32[1 + i] = (uint32_t)(uintptr_t)(thunk_table + 8 * i);
    }
    if (argc < 0 || argc > 64) argc = 0;
    for (int i = 0; i < argc; i++) argv32[i] = (uint32_t)(uintptr_t)argv[i];
    argv32[argc] = 0;
    int status = elf_enter(entry, (unsigned int)(uintptr_t)table32, argc, (unsigned int)(uintptr_t)argv32, stack_top);
    depth--;
    memcpy(table32, saved_table[level], sizeof(table32));
    memcpy(thunk_targets, saved_targets[level], sizeof(thunk_targets));
    return status;
}
