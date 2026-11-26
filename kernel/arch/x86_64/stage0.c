/* Stage 0 of the x86_64 port: prove the long-mode boot path on Legacy BIOS
 * and UEFI. Prints the Multiboot memory map to the VGA text screen. */
#include <stdint.h>
#include "multiboot.h"
#include "cpu.h"
#include "memory64.h"

__attribute__((section(".multiboot"), used))
const unsigned int multiboot_header[] = { 0x1BADB002, 0, -(0x1BADB002) };

static volatile uint16_t *const vga = (volatile uint16_t *)0xb8000;
static int row, column;

static inline void outb(uint16_t port, uint8_t value) { __asm__ volatile("outb %0, %1" :: "a"(value), "Nd"(port)); }
static inline uint8_t inb(uint16_t port) { uint8_t v; __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(port)); return v; }
/* COM1 mirrors the console: UEFI machines have no VGA text mode. */
static void serial_put(char c)
{
    for (int i = 0; i < 100000 && !(inb(0x3fd) & 0x20); i++) {}
    outb(0x3f8, (uint8_t)c);
}
static void put(char c)
{
    serial_put(c);
    if (c == '\n') { row++; column = 0; return; }
    if (row >= 25) return;
    vga[row * 80 + column] = 0x0f00 | (unsigned char)c;
    if (++column == 80) { row++; column = 0; }
}
static void text(const char *s) { while (*s) put(*s++); }
static void hex(uint64_t value)
{
    text("0x");
    for (int shift = 60; shift >= 0; shift -= 4) put("0123456789abcdef"[(value >> shift) & 15]);
}
static void decimal(uint64_t value)
{
    char digits[21]; int n = 0;
    do digits[n++] = (char)('0' + value % 10); while (value /= 10);
    while (n) put(digits[--n]);
}

/* Stage 1b, memory: every page reachable through the direct map, a page
 * above 4 GiB mapped into a second address space and read back. */
static int check_page(uint64_t page, uint64_t space, uint64_t virt, uint64_t seed)
{
    volatile uint64_t *direct = phys_to_virt(page);
    for (unsigned int i = 0; i < PAGE_SIZE / 8; i++) direct[i] = seed ^ i;
    if (paging_map(space, virt, page, PAGE_SIZE, PTE_WRITE) || paging_lookup(space, virt) != page) return 1;
    paging_switch(space);
    volatile uint64_t *mapped = (volatile uint64_t *)(uintptr_t)virt;
    int bad = 0;
    for (unsigned int i = 0; i < PAGE_SIZE / 8; i++) bad |= mapped[i] != (seed ^ i);
    mapped[7] = ~seed;
    paging_switch(paging_kernel_space());
    bad |= direct[7] != ~seed;
    paging_unmap(space, virt, PAGE_SIZE);
    bad |= paging_lookup(space, virt) != (uint64_t)-1;
    return bad;
}
static void memory_stage(const MultibootInfo *info)
{
    if (memory64_init(info)) { text("memory: no usable memory map\n"); return; }
    text("RAM: "); decimal(memory64_total_pages() * PAGE_SIZE >> 20);
    text(" MiB usable, "); decimal(memory64_free_pages() * PAGE_SIZE >> 20);
    text(" MiB free, highest "); hex(memory64_highest()); text("\n");
    uint64_t space = paging_new_space(), before = memory64_free_pages();
    uint64_t low = phys_alloc(), high = phys_alloc_above(4ULL << 30);
    int bad = !space || !low || check_page(low, space, 0x0000700000000000ULL, 0x1234);
    if (high) bad |= check_page(high, space, 0x0000700000200000ULL, 0xfedcba9876543210ULL);
    /* Many pages: all different, all given back. */
    static uint64_t pages[2048];
    for (unsigned int i = 0; i < 2048; i++) {
        pages[i] = phys_alloc();
        bad |= !pages[i] || (i && pages[i] == pages[i - 1]);
    }
    for (unsigned int i = 0; i < 2048; i++) phys_free(pages[i]);
    phys_free(low);
    if (high) phys_free(high);
    /* The test space keeps its page tables; only the data pages are back. */
    bad |= before - memory64_free_pages() > 8;
    text(bad ? "memory test: FAILED\n" : high ? "memory test above 4 GiB: OK\n" : "memory test: OK (no RAM above 4 GiB)\n");
}

static void vga_report(const char *report)
{
    row = 13; column = 0;
    for (const char *p = report; *p; p++) {
        if (*p == '\n') { row++; column = 0; continue; }
        if (row < 25) vga[row * 80 + column] = 0x4f00 | (unsigned char)*p;
        if (++column == 80) { row++; column = 0; }
    }
}

void kernel_main(uint32_t magic, const MultibootInfo *info)
{
    outb(0x3f9, 0); outb(0x3fb, 0x80); outb(0x3f8, 1); outb(0x3f9, 0);   /* 115200 baud */
    outb(0x3fb, 3); outb(0x3fa, 0xc7);                                   /* 8N1, FIFO */
    for (int i = 0; i < 80 * 25; i++) vga[i] = 0x0f20;
    cpu_init();
    cpu_report_output = vga_report;
    text("Barnix x86_64: long mode OK\n");
    uint64_t rsp;
    __asm__ volatile("mov %%rsp, %0" : "=r"(rsp));
    text("stack "); hex(rsp); text(", pointer size "); put('0' + (int)sizeof(void *)); text("\n");
    if (magic != MULTIBOOT_BOOT_MAGIC) { text("bad Multiboot magic "); hex(magic); text("\n"); return; }
    text("memory: lower "); hex(info->mem_lower); text(" KiB, upper "); hex(info->mem_upper); text(" KiB\n");
    if (info->flags & (1U << 6)) {
        uint64_t total = 0;
        for (uint32_t offset = 0; offset < info->mmap_length;) {
            const uint32_t *record = (const uint32_t *)(uintptr_t)(info->mmap_addr + offset);
            uint64_t base = record[1] | (uint64_t)record[2] << 32, size = record[3] | (uint64_t)record[4] << 32;
            text("  "); hex(base); text(" + "); hex(size); text(record[5] == 1 ? " usable\n" : " reserved\n");
            if (record[5] == 1) total += size;
            offset += record[0] + 4;
        }
        text("usable RAM: "); hex(total >> 20); text(" MiB\n");
    }
    memory_stage(info);
    text("stage 0 done\n");

    /* Exception self-test: "fault=div|gp|pf|stack" on the GRUB command line. */
    const char *line = (info->flags & MULTIBOOT_CMDLINE) ? (const char *)(uintptr_t)info->command_line : "";
    const char *fault = 0;
    for (const char *p = line; *p; p++)
        if (p[0] == 'f' && p[1] == 'a' && p[2] == 'u' && p[3] == 'l' && p[4] == 't' && p[5] == '=') fault = p + 6;
    if (!fault) return;
    text("triggering fault: "); text(fault); text("\n");
    if (fault[0] == 'd') __asm__ volatile("xor %%ecx, %%ecx; mov $1, %%eax; xor %%edx, %%edx; div %%ecx" ::: "rax", "rcx", "rdx");
    if (fault[0] == 'g') { volatile uint64_t *bad = (volatile uint64_t *)0x8000000000000000ULL; (void)*bad; }
    if (fault[0] == 'p') { volatile uint64_t *far = (volatile uint64_t *)0x100000000000ULL; (void)*far; }
    /* A stack in unmapped memory: the #PF cannot be pushed, so the double
     * fault must arrive on its own IST stack. */
    if (fault[0] == 's') __asm__ volatile("mov $0x100000000000, %%rsp; push %%rax" ::: "memory");
    text("fault did not trigger\n");
}
