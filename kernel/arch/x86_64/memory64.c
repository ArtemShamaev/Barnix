/* x86_64 physical memory and page tables. One bit per 4 KiB page of all
 * usable RAM in the Multiboot map (up to MEMORY64_CAP, also above 4 GiB);
 * the kernel image, low memory and everything GRUB handed over stay
 * reserved. Every usable range is mapped again at DIRECT_BASE (2 MiB pages
 * where aligned), so the kernel reaches any page without temporary
 * mappings; the boot identity map of the first 4 GiB is kept. */
#include "memory64.h"

#define MEMORY64_CAP (128ULL << 30)   /* bitmap of 4 MiB at most */
#define LARGE_PAGE (2ULL << 20)
#define RESERVED_MAX 80

extern char kernel_end[];

static uint64_t *bitmap;              /* 1 = used or not RAM */
static uint64_t page_count;           /* pages the bitmap covers */
static uint64_t free_pages, usable_pages, highest, search_hint;
static int direct_ready;
static uint64_t kernel_space;

static uint64_t reserved_start[RESERVED_MAX], reserved_end[RESERVED_MAX];
static unsigned int reserved_count;

static void reserve(uint64_t start, uint64_t bytes)
{
    if (!bytes || reserved_count == RESERVED_MAX) return;
    reserved_start[reserved_count] = start & ~(PAGE_SIZE - 1);
    reserved_end[reserved_count++] = (start + bytes + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
}
static uint64_t string_bytes(uint32_t address)
{
    if (!address) return 0;
    const char *s = (const char *)(uintptr_t)address;
    uint64_t n = 0;
    while (n < 4096 && s[n]) n++;
    return n + 1;
}

static int used(uint64_t page) { return (bitmap[page / 64] >> (page % 64)) & 1; }
static void mark(uint64_t page, int on)
{
    if (page >= page_count || used(page) == on) return;
    if (on) { bitmap[page / 64] |= 1ULL << (page % 64); free_pages--; }
    else { bitmap[page / 64] &= ~(1ULL << (page % 64)); free_pages++; }
}

/* Walks the Multiboot memory map: visit(base, end) for each usable range. */
static void each_usable(const MultibootInfo *info, void (*visit)(uint64_t, uint64_t, void *), void *context)
{
    if (!(info->flags & (1U << 6)) || !info->mmap_addr || info->mmap_length > 65536) {
        if (info->flags & 1U) visit(0x100000ULL, 0x100000ULL + (uint64_t)info->mem_upper * 1024, context);
        return;
    }
    for (uint32_t offset = 0; offset + 24 <= info->mmap_length;) {
        const uint32_t *record = (const uint32_t *)(uintptr_t)(info->mmap_addr + offset);
        if (record[0] < 20 || record[0] > info->mmap_length - offset - 4) break;
        uint64_t base = record[1] | (uint64_t)record[2] << 32, size = record[3] | (uint64_t)record[4] << 32;
        if (record[5] == 1 && size) {
            uint64_t end = base + size > MEMORY64_CAP ? MEMORY64_CAP : base + size;
            base = (base + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
            end &= ~(PAGE_SIZE - 1);
            if (base < end) visit(base, end, context);
        }
        offset += record[0] + 4;
    }
}
static void find_highest(uint64_t base, uint64_t end, void *context)
{
    (void)base; (void)context;
    if (end > highest) highest = end;
}
/* The bitmap's place: usable RAM below 4 GiB that nothing reserved touches. */
static void place_bitmap(uint64_t base, uint64_t end, void *context)
{
    uint64_t bytes = *(uint64_t *)context;
    if (bitmap || base >= (4ULL << 30)) return;
    if (end > (4ULL << 30)) end = 4ULL << 30;
    uint64_t start = base;
    for (int moved = 1; moved;) {
        moved = 0;
        for (unsigned int i = 0; i < reserved_count; i++)
            if (reserved_start[i] < start + bytes && reserved_end[i] > start) { start = reserved_end[i]; moved = 1; }
    }
    if (start + bytes <= end) bitmap = (uint64_t *)(uintptr_t)start;
}
static void free_range(uint64_t base, uint64_t end, void *context)
{
    (void)context;
    usable_pages += (end - base) / PAGE_SIZE;
    for (uint64_t page = base / PAGE_SIZE; page < end / PAGE_SIZE; page++) mark(page, 0);
}

void *phys_to_virt(uint64_t physical)
{
    if (!direct_ready) return (void *)(uintptr_t)physical;   /* identity map, below 4 GiB */
    return (void *)(uintptr_t)(DIRECT_BASE + physical);
}

uint64_t phys_alloc_above(uint64_t minimum)
{
    uint64_t page = minimum / PAGE_SIZE;
    while (page < page_count) {
        uint64_t word = bitmap[page / 64] | ((1ULL << (page % 64)) - 1);   /* bits below page count as used */
        if (word == ~0ULL) { page = (page / 64 + 1) * 64; continue; }
        page = (page & ~63ULL) + (uint64_t)__builtin_ctzll(~word);
        if (page >= page_count) break;
        /* Before the direct map exists only the identity-mapped 4 GiB are reachable. */
        if (!direct_ready && page >= (4ULL << 30) / PAGE_SIZE) return 0;
        mark(page, 1);
        uint64_t *p = phys_to_virt(page * PAGE_SIZE);
        for (unsigned int i = 0; i < PAGE_SIZE / 8; i++) p[i] = 0;
        return page * PAGE_SIZE;
    }
    return 0;
}
uint64_t phys_alloc(void)
{
    uint64_t page = phys_alloc_above(search_hint);
    if (!page && search_hint) page = phys_alloc_above(0);
    if (page) search_hint = page + PAGE_SIZE;
    return page;
}
void phys_free(uint64_t page)
{
    page /= PAGE_SIZE;
    if (page < page_count && page >= 0x100000ULL / PAGE_SIZE) {
        mark(page, 0);
        if (page * PAGE_SIZE < search_hint) search_hint = page * PAGE_SIZE;
    }
}
uint64_t memory64_free_pages(void) { return free_pages; }
uint64_t memory64_total_pages(void) { return usable_pages; }
uint64_t memory64_highest(void) { return highest; }

/* ---- page tables ---- */
static uint64_t *table(uint64_t entry) { return phys_to_virt(entry & PTE_ADDRESS); }
/* The next level under table[index]: created when missing (create), 0 when
 * missing or a large page is in the way. */
static uint64_t *next(uint64_t *level, unsigned int index, int create, uint64_t flags)
{
    uint64_t entry = level[index];
    if (entry & PTE_PRESENT) {
        if (entry & PTE_LARGE) return 0;
        if (flags & PTE_USER) level[index] = entry | PTE_USER;
        return table(entry);
    }
    if (!create) return 0;
    uint64_t page = phys_alloc();
    if (!page) return 0;
    level[index] = page | PTE_PRESENT | PTE_WRITE | (flags & PTE_USER);
    return table(level[index]);
}
static unsigned int index_of(uint64_t virt, int level) { return (unsigned int)(virt >> (12 + 9 * level)) & 511; }

static int map(uint64_t space, uint64_t virt, uint64_t phys, uint64_t size, uint64_t flags, int large)
{
    while (size) {
        uint64_t *pml4 = phys_to_virt(space);
        uint64_t *pdpt = next(pml4, index_of(virt, 3), 1, flags);
        uint64_t *pd = pdpt ? next(pdpt, index_of(virt, 2), 1, flags) : 0;
        if (!pd) return -1;
        if (large && !(virt % LARGE_PAGE) && !(phys % LARGE_PAGE) && size >= LARGE_PAGE && !(pd[index_of(virt, 1)] & PTE_PRESENT)) {
            pd[index_of(virt, 1)] = phys | flags | PTE_PRESENT | PTE_LARGE;
            virt += LARGE_PAGE; phys += LARGE_PAGE; size -= LARGE_PAGE;
            continue;
        }
        uint64_t *pt = next(pd, index_of(virt, 1), 1, flags);
        if (!pt) return -1;
        pt[index_of(virt, 0)] = phys | flags | PTE_PRESENT;
        virt += PAGE_SIZE; phys += PAGE_SIZE; size = size > PAGE_SIZE ? size - PAGE_SIZE : 0;
    }
    return 0;
}
int paging_map(uint64_t space, uint64_t virt, uint64_t phys, uint64_t size, uint64_t flags)
{
    return map(space, virt & ~(PAGE_SIZE - 1), phys & ~(PAGE_SIZE - 1), size, flags & ~PTE_LARGE, 0);
}

static uint64_t current_space(void)
{
    uint64_t cr3;
    __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
    return cr3 & PTE_ADDRESS;
}
void paging_unmap(uint64_t space, uint64_t virt, uint64_t size)
{
    int here = space == current_space();
    for (virt &= ~(PAGE_SIZE - 1); size; virt += PAGE_SIZE, size = size > PAGE_SIZE ? size - PAGE_SIZE : 0) {
        uint64_t *pml4 = phys_to_virt(space);
        uint64_t *pdpt = next(pml4, index_of(virt, 3), 0, 0);
        uint64_t *pd = pdpt ? next(pdpt, index_of(virt, 2), 0, 0) : 0;
        uint64_t *pt = pd ? next(pd, index_of(virt, 1), 0, 0) : 0;
        if (!pt) continue;
        pt[index_of(virt, 0)] = 0;
        if (here) __asm__ volatile("invlpg (%0)" :: "r"(virt) : "memory");
    }
}
uint64_t paging_lookup(uint64_t space, uint64_t virt)
{
    uint64_t entry = ((uint64_t *)phys_to_virt(space))[index_of(virt, 3)];
    for (int level = 2; level >= 0; level--) {
        if (!(entry & PTE_PRESENT)) return (uint64_t)-1;
        entry = table(entry)[index_of(virt, level)];
        if (level && (entry & PTE_LARGE) && (entry & PTE_PRESENT)) {
            uint64_t span = 1ULL << (12 + 9 * level);
            return (entry & PTE_ADDRESS & ~(span - 1)) | (virt & (span - 1));
        }
    }
    return entry & PTE_PRESENT ? (entry & PTE_ADDRESS) | (virt & (PAGE_SIZE - 1)) : (uint64_t)-1;
}
uint64_t paging_kernel_space(void) { return kernel_space; }
/* The kernel's PML4 entries are shared: the identity map and the direct map
 * exist in every address space. */
uint64_t paging_new_space(void)
{
    uint64_t space = phys_alloc();
    if (!space) return 0;
    uint64_t *to = phys_to_virt(space), *from = phys_to_virt(kernel_space);
    for (unsigned int i = 0; i < 512; i++) to[i] = from[i];
    return space;
}
void paging_switch(uint64_t space) { __asm__ volatile("mov %0, %%cr3" :: "r"(space) : "memory"); }

static void map_direct(uint64_t base, uint64_t end, void *context)
{
    int *failed = context;
    if (map(kernel_space, DIRECT_BASE + base, base, end - base, PTE_WRITE, 1)) *failed = 1;
}

int memory64_init(const MultibootInfo *info)
{
    if (!info) return -1;
    kernel_space = current_space();
    /* boot.S maps the low 4 GiB at DIRECT_BASE for the main kernel; here the direct map is built
     * for all RAM from the memory map instead. */
    ((uint64_t *)(uintptr_t)kernel_space)[256] = 0;
    paging_switch(kernel_space);
    reserve(0, 0x100000ULL);   /* real-mode memory: BIOS data, processor start-up code */
    reserve(0x100000ULL, (uint64_t)(uintptr_t)kernel_end - 0x100000ULL);
    reserve((uint64_t)(uintptr_t)info, sizeof(*info));
    if (info->flags & MULTIBOOT_CMDLINE) reserve(info->command_line, string_bytes(info->command_line));
    if (info->flags & (1U << 7)) reserve(info->drives_addr, info->drives_length);
    if (info->flags & (1U << 8)) reserve(info->config_table, 512);
    if (info->flags & (1U << 9)) reserve(info->boot_loader_name, string_bytes(info->boot_loader_name));
    if (info->flags & (1U << 10)) reserve(info->apm_table, 64);
    if (info->flags & (1U << 11)) { reserve(info->vbe_control_info, 512); reserve(info->vbe_mode_info, 256); }
    if ((info->flags & MULTIBOOT_MODULES) && info->module_count <= 32) {
        const MultibootModule *module = (const MultibootModule *)(uintptr_t)info->modules;
        reserve(info->modules, info->module_count * sizeof(*module));
        for (uint32_t i = 0; i < info->module_count; i++) {
            if (module[i].end > module[i].start) reserve(module[i].start, module[i].end - module[i].start);
            reserve(module[i].command_line, string_bytes(module[i].command_line));
        }
    }
    if (info->flags & (1U << 6)) reserve(info->mmap_addr, info->mmap_length);

    each_usable(info, find_highest, 0);
    if (!highest) return -1;
    page_count = highest / PAGE_SIZE;
    uint64_t bytes = (page_count + 63) / 64 * 8;
    each_usable(info, place_bitmap, &bytes);
    if (!bitmap) return -1;
    reserve((uint64_t)(uintptr_t)bitmap, bytes);
    for (uint64_t i = 0; i < bytes / 8; i++) bitmap[i] = ~0ULL;
    free_pages = 0;
    each_usable(info, free_range, 0);
    for (unsigned int i = 0; i < reserved_count; i++)
        for (uint64_t page = reserved_start[i] / PAGE_SIZE; page < reserved_end[i] / PAGE_SIZE && page < page_count; page++)
            mark(page, 1);
    search_hint = 0x100000ULL;

    int failed = 0;
    each_usable(info, map_direct, &failed);
    if (failed) return -1;
    direct_ready = 1;
    return 0;
}
