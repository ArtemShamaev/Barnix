#include "mouse.h"
#include "barnix.h"
#include "fs.h"
#include "text.h"
#include "lang.h"
#include "elf.h"
#include "disk.h"
#include "multiboot.h"
#include "console_video.h"
#include "video_rgb.h"
#include "memory.h"
#include "acpi.h"
#include "smp.h"
#include "irq.h"
#include "audio.h"
#include "storage_pci.h"
#include "linux_limits.h"
#include "net.h"
#include "usb_xhci.h"
#include "linux_idt.h"
#include "linux_tss.h"
#include "linux_exec.h"
#include "linux_task.h"
#include "fault.h"
#include "version.h"
#include "build/boot_logo.h"
#ifdef BARNIX_SETUP
#include "Setup/setup.h"
#endif
__attribute__((section(".multiboot"), used))
const unsigned int multiboot_header[] = {
    0x1BADB002,
#ifdef BARNIX_EFI
    4, -(0x1BADB002 + 4),
    0, 0, 0, 0, 0, /* unused address fields */
    0, 800, 600, 32
#else
    0, -(0x1BADB002)
#endif
};
void bssh_main(void);

/* The boot screen uses the text console on VGA and framebuffer machines. */
static unsigned int boot_step;
static const char *boot_services[10];
static unsigned int boot_service_count;
static void boot_fill(int x, int y, int width, unsigned char color, char ch)
{
    for (int i = 0; i < width; i++)
        console_cells[y * 80 + x + i] = ((unsigned short)color << 8) | (unsigned char)ch;
}
static void boot_label(int x, int y, unsigned char color, const char *message)
{
    while (*message && x < 80 && y < 25)
        console_cells[y * 80 + x++] = ((unsigned short)color << 8) | (unsigned char)*message++;
}
/* On a framebuffer (UEFI): the Barnix mark, the version and a progress bar,
 * drawn in true color; the shell's first frame replaces it. */
static void boot_graphic(const char *service, unsigned int percent)
{
    static int painted;
    enum { SKY = 0x10243b, MINT = 0x8ce8e3 };
    unsigned int w, h;
    if (console_display(&w, &h)) return;
    int cx = (int)w / 2, top = (int)h / 2 - 150;
    if (!painted) {
        painted = 1;
        console_fill(0, 0, w, h, SKY);
        console_image(cx - BOOT_LOGO_SIZE / 2, top, BOOT_LOGO_SIZE, BOOT_LOGO_SIZE, boot_logo, SKY);
        console_text_rgb(cx - 3 * 8 * 6 / 2, top + 150, "Barnix", 0xffffff, SKY, 3);
        console_text_rgb(cx - (int)(sizeof(BARNIX_VERSION) - 1) * 4, top + 204, BARNIX_VERSION, 0x7bd7dc, SKY, 1);
    }
    console_fill(cx - 160, top + 244, 320, 4, 0x1d3d58);
    console_fill(cx - 160, top + 244, 320 * (int)percent / 100, 4, MINT);
    const char *text = service ? service : "Ready";
    console_fill(cx - 200, top + 262, 400, 16, SKY);
    console_text_rgb(cx - (int)strlen(text) * 4, top + 262, text, 0x9fb6c8, SKY, 1);
}
static void boot_draw(const char *service)
{
#ifdef BARNIX_EFI
    const unsigned int stages = 8;
#else
    const unsigned int stages = 7;
#endif
    unsigned int percent = boot_service_count * 100 / stages;
    char number[5] = {0};
    number[0] = '0' + percent / 100;
    number[1] = '0' + (percent / 10) % 10;
    number[2] = '0' + percent % 10;
    number[3] = '%';
    boot_step++;
    if (console_graphics()) { boot_graphic(service, percent); return; }
    for (int y = 0; y < 25; y++) boot_fill(0, y, 80, 0x10, ' ');
    boot_fill(0, 0, 80, 0x30, ' ');
    boot_label(4, 0, 0x3f, "BARNIX");
    boot_label(64, 0, 0x3b, "SYSTEM START");
    boot_label(11, 4, 0x0b, "[ B ]");
    boot_label(19, 4, 0x0f, "BARNIX " BARNIX_VERSION);
    boot_label(19, 5, 0x08, "Initializing your workspace");
    boot_fill(11, 7, 58, 0x18, ' ');
    boot_label(13, 7, 0x1f, "STARTUP SEQUENCE");
    boot_label(60, 7, 0x1b, "STATUS");
    /* Keep the current stage visible when the log grows beyond the panel. */
    unsigned int first = boot_service_count > 5 ? boot_service_count - 5 : 0;
    int row = 9;
    for (unsigned int i = first; i < boot_service_count; i++, row++) {
        boot_label(13, row, 0x0a, "[OK]");
        boot_label(20, row, 0x07, boot_services[i]);
    }
    if (service) {
        boot_label(13, row, 0x0b, boot_step & 1 ? "[>>]" : "[ >]");
        boot_label(20, row, 0x0f, service);
    } else if (percent == 100) {
        boot_label(13, row, 0x0a, "[OK]");
        boot_label(20, row, 0x0f, "Ready");
    }
    boot_fill(11, 17, 58, 0x18, ' ');
    boot_label(13, 17, 0x1f, percent == 100 ? "READY" : "LOADING");
    boot_label(62, 17, 0x1f, number);
    boot_fill(13, 19, 54, 0x08, '-');
    boot_fill(13, 19, (int)(54 * percent / 100), 0x0b, '=');
    if (service && percent < 100) boot_label(13 + (int)(54 * percent / 100), 19, 0x0f, ">");
    boot_label(11, 22, 0x08, "Barnix is preparing devices and services");
    boot_label(11, 23, 0x08, "Starting the Barnix command environment");
    console_present();
}
#ifdef BARNIX_EFI
static void boot_pci_progress(unsigned int bus)
{
    (void)bus;
    boot_draw("PCI resource scan");
}
#endif
static void boot_complete(const char *service)
{
    if (boot_service_count < 10) boot_services[boot_service_count++] = service;
    boot_draw(0);
}


static int prepare_live(const MultibootInfo *info)
{
    if (!(info->flags & MULTIBOOT_MODULES) || !info->module_count || !info->modules)
        return -1;
    const MultibootModule *module = (const MultibootModule *)(uintptr_t)info->modules;
    if (module->end <= module->start ||
        disk_init_from_memory((void *)(uintptr_t)module->start, module->end - module->start))
        return -1;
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
        const char *device=disk_device_name(i);
        for(int p=0;p<=4;p++) {
            char path[40];strcpy(path,device);
            if(p){int n=strlen(path);path[n]='p';path[n+1]='0'+p;path[n+2]=0;}
            if (!disk_select(path) && !disk_read(2, super) &&
                super[56] == 0x53 && super[57] == 0xef && !memcmp(super + 104, uuid, 16)) return 0;
        }
    }
    return -1;
}

void kernel_main(unsigned int magic, const MultibootInfo *info)
{
    fault_init();   /* from here on a CPU exception shows a panic, not a reboot */
    irq_pic_init();
    if (magic == MULTIBOOT_BOOT_MAGIC) { memory_init(info); acpi_init(info); }
    linux_state_init();   /* the Linux ABI tables, before other kernel blocks */
    if (memory_available() >= (128U << 20)) elf_linux_prepare();   /* Barnix commands from fish; little RAM: at first use */
#ifdef BARNIX_EFI
    /* A framebuffer above 4 GiB (Intel laptops) is moved below it first. */
    static MultibootInfo lowered;
    if (magic == MULTIBOOT_BOOT_MAGIC && info && (info->flags & (1U << 12))) {
        int force = (info->flags & MULTIBOOT_CMDLINE) && info->command_line &&
                    strstr((const char *)info->command_line, "fbmove");
        uint64_t fb = info->framebuffer_low | ((uint64_t)info->framebuffer_high << 32);
        int in_window = fb < LINUX_LARGE_BASE + (uint64_t)LINUX_LARGE_ARENA_SIZE &&
                        fb + (uint64_t)info->framebuffer_pitch * info->framebuffer_height > LINUX_LARGE_BASE;
        if (info->framebuffer_high || force || in_window) {
            storage_pci_boot_memory(info, 0);
            uint64_t moved = storage_pci_lower_framebuffer(info->framebuffer_low | ((uint64_t)info->framebuffer_high << 32), force);
            if (moved) { lowered = *info; lowered.framebuffer_low = (uint32_t)moved; lowered.framebuffer_high = 0; info = &lowered; }
        }
    }
#endif
    if (magic == MULTIBOOT_BOOT_MAGIC) console_video_init(info);
    if (!console_graphics()) console_font_init();
#ifndef BARNIX_EFI
    if (!console_graphics()) video_legacy_init();
#endif
    boot_draw("Preparing hardware");
#ifdef BARNIX_EFI
    if (magic == MULTIBOOT_BOOT_MAGIC)
    {
        storage_pci_boot_memory(info, boot_pci_progress);
        storage_pci_clear_large_window();
    }
    boot_complete("PCI resource map");
#endif
#ifdef BARNIX_LINUX_SELFTEST
    if (magic == MULTIBOOT_BOOT_MAGIC && info &&
        (info->flags & MULTIBOOT_CMDLINE) && info->command_line &&
        strstr((const char *)info->command_line, "linux-selftest"))
    {
        if (prepare_live(info) || disk_select("ram0") || fs_init())
            panic("Linux selftest requires a compatible ext2 module");
        extern int linux_trace;
        linux_trace = strstr((const char *)info->command_line, "linux-trace") != NULL;
        /* linux-run: programs as in the shell, with the timer (see below). */
        if (!strstr((const char *)info->command_line, "linux-run")) linux_abi_selftest(strstr((const char *)info->command_line, "linux-bigfile") != NULL,
                           strstr((const char *)info->command_line, "linux-gcc") != NULL,
                           strstr((const char *)info->command_line, "linux-compile") != NULL,
                           strstr((const char *)info->command_line, "linux-libc") != NULL,
                           strstr((const char *)info->command_line, "linux-stdlib-compile") != NULL);
    }
#endif
    /* Linux task CPU state is installed only while linux_run is active. */
    boot_draw("Video console");
    boot_complete("Video console");
    boot_draw("Input devices");
    mouse_init(); boot_complete("Input devices");
    boot_draw("Processor cores");
    smp_init();
    irq_init();   /* timer interrupt after the IDT and the extra cores; sti on this core only */
    boot_complete("Processor cores");
    boot_draw("Audio subsystem");
    audio_init(); boot_complete("Audio subsystem");
    boot_draw("Network adapters");
    net_init(); boot_complete("Network adapters");
#ifdef BARNIX_LINUX_SELFTEST
    if (magic == MULTIBOOT_BOOT_MAGIC && info && (info->flags & MULTIBOOT_CMDLINE) && info->command_line &&
        strstr((const char *)info->command_line, "linux-run")) linux_run_commands();
#endif
    /* Scratchpad DMA memory must be reserved before the first program takes
     * the remaining arena. Some physical xHCI hosts request over 32 pages. */
    boot_draw("USB controllers");
    usb_xhci_controller_count(); boot_complete("USB controllers");

    if (magic != MULTIBOOT_BOOT_MAGIC || !info)
        panic(tr("Multiboot boot information missing"));

    int live_only = (info->flags & MULTIBOOT_CMDLINE) && info->command_line &&
                    strcmp((const char *)(uintptr_t)info->command_line, "live") == 0;
    #ifdef BARNIX_SETUP
    live_only = 1;
    #endif
    boot_draw("Live filesystem");
    int have_live = prepare_live(info) == 0;
    if (have_live && !disk_select("ram0") && !fs_init()) elf_cache_recovery();
    boot_complete("Live filesystem");
    const char *root_uuid = NULL;
    if ((info->flags & MULTIBOOT_CMDLINE) && info->command_line)
        root_uuid = strstr((const char *)(uintptr_t)info->command_line, "root_uuid=");
    int ready = !live_only && (root_uuid ? select_boot_uuid(root_uuid + 10) : disk_init()) == 0 && fs_init() == 0;
    if (!live_only && root_uuid && !ready) panic("Installed root UUID not found or filesystem damaged");
    if (!ready)
    {
        if (!have_live || disk_select("ram0") || fs_init())
            panic(tr("No supported ext2 disk or CD/DVD filesystem module"));
        println(YELLOW, tr("CD/DVD live mode: changes are stored in RAM only"));
    }

    if (!have_live) elf_cache_recovery();
    boot_draw("System services");
    system_init();
    boot_complete("System services");

    #ifdef BARNIX_SETUP
    setup_run(info);
    #endif
    clear();
    println(YELLOW, tr("starting shell..."));

    bssh_main();

    while (1)
        __asm__ volatile("hlt");
}
