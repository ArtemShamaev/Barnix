/* Stage 2 of the x86_64 port: the 64-bit kernel starts the shared Barnix
 * subsystems (console, keyboard, timer, disks, filesystem) and the shell.
 * Programs (Barnix, Linux i386) follow in stages 3 and 4. */
#include "barnix.h"
#include "fs.h"
#include "text.h"
#include "lang.h"
#include "disk.h"
#include "multiboot.h"
#include "console_video.h"
#include "video_rgb.h"
#include "memory.h"
#include "acpi.h"
#include "irq.h"
#include "cpu.h"
#include "version.h"
#include "linux_task.h"
#include "mouse.h"
#include "usb_xhci.h"
#include "audio.h"
#include "smp.h"
#include "net.h"
#include "storage_pci.h"
#include "linux_limits.h"
#ifdef BARNIX_SETUP
#include "Setup/setup.h"
#endif
#include "elf.h"

__attribute__((section(".multiboot"), used))
const unsigned int multiboot_header[] = {
#ifdef BARNIX_EFI
    0x1BADB002, 4, -(0x1BADB002 + 4), 0, 0, 0, 0, 0, 0, 800, 600, 32
#else
    0x1BADB002, 0, -(0x1BADB002)
#endif
};
void bssh_main(void);
extern int linux_trace;

static void console_report(const char *text) { print(RED, text); }

static int prepare_live(const MultibootInfo *info)
{
    if (!(info->flags & MULTIBOOT_MODULES) || !info->module_count || !info->modules) return -1;
    const MultibootModule *module = (const MultibootModule *)(uintptr_t)info->modules;
    if (module->end <= module->start || disk_init_from_memory((void *)(uintptr_t)module->start, module->end - module->start)) return -1;
    return 0;
}

/* GRUB passes the UUID of the filesystem it actually booted. Device names
 * may change when the installed disk moves between IDE slots or USB/ATA. */
static int select_boot_uuid(const char *text)
{
    unsigned char uuid[16];
    int at = 0;
    for (int i = 0; i < 36; i++) {
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (text[i] != '-') return -1; continue; }
        unsigned int c = text[i], value;
        if (c >= '0' && c <= '9') value = c - '0';
        else if (c >= 'a' && c <= 'f') value = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') value = c - 'A' + 10;
        else return -1;
        if (!(at & 1)) uuid[at / 2] = value << 4;
        else uuid[at / 2] |= value;
        at++;
    }
    if (text[36] && text[36] != ' ') return -1;
    int count = disk_device_count();
    unsigned char super[512];
    for (int i = 0; i < count; i++) {
        const char *device = disk_device_name(i);
        for (int p = 0; p <= 4; p++) {
            char path[40]; strcpy(path, device);
            if (p) { int n = strlen(path); path[n] = 'p'; path[n + 1] = '0' + p; path[n + 2] = 0; }
            if (!disk_select(path) && !disk_read(2, super) &&
                super[56] == 0x53 && super[57] == 0xef && !memcmp(super + 104, uuid, 16)) return 0;
        }
    }
    return -1;
}

void kernel_main(unsigned int magic, const MultibootInfo *info)
{
    cpu_init();   /* from here on a CPU exception shows a panic, not a reboot */
    irq_pic_init();
    if (magic == MULTIBOOT_BOOT_MAGIC) { memory_init(info); acpi_init(info); }
    linux_state_init();   /* the Linux ABI tables, before other kernel blocks */
    if (memory_available() >= (128U << 20)) elf_linux_prepare();   /* Barnix commands from fish; little RAM: at first use */
#ifdef BARNIX_EFI
    /* A framebuffer above 4 GiB (Intel laptops) is moved below it first: Linux programs map it with 32-bit addresses. */
    static MultibootInfo lowered;
    if (magic == MULTIBOOT_BOOT_MAGIC && info && (info->flags & (1U << 12))) {
        int force = (info->flags & MULTIBOOT_CMDLINE) && info->command_line &&
                    strstr((const char *)(uintptr_t)info->command_line, "fbmove");
        uint64_t fb = info->framebuffer_low | ((uint64_t)info->framebuffer_high << 32);
        int in_window = fb < LINUX_LARGE_BASE + (uint64_t)LINUX_LARGE_ARENA_SIZE &&
                        fb + (uint64_t)info->framebuffer_pitch * info->framebuffer_height > LINUX_LARGE_BASE;
        if (info->framebuffer_high || force || in_window) {
            storage_pci_boot_memory(info, 0);
            uint64_t moved = storage_pci_lower_framebuffer(fb, force);
            if (moved) { lowered = *info; lowered.framebuffer_low = (uint32_t)moved; lowered.framebuffer_high = 0; info = &lowered; }
        }
    }
#endif
    if (magic == MULTIBOOT_BOOT_MAGIC) console_video_init(info);
    if (!console_graphics()) console_font_init();
#ifndef BARNIX_EFI
    if (!console_graphics()) video_legacy_init();
#endif
#ifdef BARNIX_EFI
    if (magic == MULTIBOOT_BOOT_MAGIC) {
        storage_pci_boot_memory(info, 0);
        storage_pci_clear_large_window();
    }
#endif
    cpu_report_output = console_report;
#ifdef K64_TRACE
    linux_trace = 1;   /* every Linux system call on the debug port */
#endif
    clear();
    println(YELLOW, "Barnix " BARNIX_VERSION " (x86_64)");
    mouse_init();
    smp_init();   /* extra cores: compute workers for programs */
    irq_init();   /* the timer after the cores: its LAPIC is the one smp_init found */
    audio_init();
    net_init();
    usb_xhci_controller_count();   /* the controllers' scratchpad memory is reserved before the first program takes the rest */
    if (magic != MULTIBOOT_BOOT_MAGIC || !info) panic("Multiboot boot information missing");

    int live_only = (info->flags & MULTIBOOT_CMDLINE) && info->command_line &&
                    strcmp((const char *)(uintptr_t)info->command_line, "live") == 0;
#ifdef BARNIX_SETUP
    live_only = 1;
#endif
    int have_live = prepare_live(info) == 0;
    if (have_live && !disk_select("ram0") && !fs_init()) elf_cache_recovery();
    const char *root_uuid = NULL;
    if ((info->flags & MULTIBOOT_CMDLINE) && info->command_line)
        root_uuid = strstr((const char *)(uintptr_t)info->command_line, "root_uuid=");
    int ready = !live_only && (root_uuid ? select_boot_uuid(root_uuid + 10) : disk_init()) == 0 && fs_init() == 0;
    if (!live_only && root_uuid && !ready) panic("Installed root UUID not found or filesystem damaged");
    if (!ready) {
        if (!have_live || disk_select("ram0") || fs_init()) panic(tr("No supported ext2 disk or CD/DVD filesystem module"));
        println(YELLOW, tr("CD/DVD live mode: changes are stored in RAM only"));
    }
    if (!have_live) elf_cache_recovery();
    system_init();
#ifdef BARNIX_SETUP
    setup_run(info);
#endif
    clear();
    println(YELLOW, tr("starting shell..."));
    bssh_main();
    for (;;) __asm__ volatile("hlt");
}
