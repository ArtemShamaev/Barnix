/* Stage 2 placeholders for what the 64-bit kernel does not have yet: USB
 * storage, Wi-Fi, audio, extra cores and programs (Barnix programs come in
 * stage 3, Linux i386 programs in stage 4). Each one reports "absent". */
#include <stdint.h>
#include "barnix.h"
#include "smp.h"
#include "audio.h"
#include "system_sound.h"
#include "net.h"
#include "irq.h"
#include "fault.h"
#include "linux_exec.h"
#include "app_abi.h"

/* Programs */
const unsigned char bssh_runner_start[1], bssh_runner_end[1];

/* ---- the stack guard of native programs ----
 * The page below a program's stack is unmapped (the 2 MiB page around it is split)
 * so an overflow faults at once instead of overwriting the program and the kernel.
 * The fault is reported and the program stopped (cpu.c), the shell stays. */
extern char boot_pd[];   /* boot.S: 2048 entries of 2 MiB pages */
#define GUARD_PAGE (APP_LOAD_END - 4096U)
#define GUARD_ACTIVE 1U   /* a native program runs */
#define GUARD_CLOSED 2U   /* ... and its guard page is unmapped */
static uint64_t guard_table[512] __attribute__((aligned(4096)));
static uint64_t guard_original;
static uint32_t guard_state;

static void guard_flush(void)
{
    uint64_t cr3;
    __asm__ volatile("mov %%cr3, %0; mov %0, %%cr3" : "=r"(cr3) :: "memory");
}
static void guard_map(int closed)
{
    uint64_t *directory = (uint64_t *)boot_pd;
    unsigned int index = GUARD_PAGE >> 21;
    if (closed) {
        if (!guard_original) guard_original = directory[index];
        uint64_t base = (uint64_t)index << 21;
        for (unsigned int i = 0; i < 512; i++) guard_table[i] = (base + ((uint64_t)i << 12)) | 0x3;
        guard_table[(GUARD_PAGE >> 12) & 511] = 0;
        directory[index] = (uint64_t)(uintptr_t)guard_table | 0x3;
    } else if (guard_original) {
        directory[index] = guard_original;
    } else return;
    guard_flush();
}
uint32_t fault_guard_enter(uint32_t image_end)
{
    uint32_t previous = guard_state;
    /* A program whose image reaches into the page keeps it (no guard). */
    int close = image_end <= GUARD_PAGE;
    guard_state = GUARD_ACTIVE | (close ? GUARD_CLOSED : 0);
    guard_map(close);
    return previous;
}
void fault_guard_leave(uint32_t previous)
{
    guard_state = previous;
    guard_map(previous & GUARD_CLOSED);
}
/* run(): the caller's arena (guard page included) is copied away and replaced. */
uint32_t fault_guard_suspend(void)
{
    uint32_t previous = guard_state;
    guard_state = 0;
    guard_map(0);
    return previous;
}
void fault_guard_resume(uint32_t previous)
{
    guard_state = previous;
    guard_map(previous & GUARD_CLOSED);
}
int fault_native_active(void) { return guard_state & GUARD_ACTIVE; }

