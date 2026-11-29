/* Linux process address spaces on the 64-bit kernel: the same interface and
 * the same page encoding as kernel/linux/linux_memory.c (the 32-bit kernel), on
 * 4-level page tables. A process space is a PML4 whose entry 0 points to its
 * own PDPT: the slots for 0..3 GiB hold per-process page directories made of
 * the kernel's supervisor-only 2 MiB identity entries, and user page tables
 * replace those entries where the process has memory (a program linked below
 * 2 GiB, and the high region 2..3 GiB). Entry 256 is the kernel's direct map
 * of the low 4 GiB, so the kernel reaches any frame whatever the process
 * windows hide: no "paging off" tricks. */
#include "linux_memory.h"
#include "linux_pages.h"
#include "app_abi.h"
#include "barnix.h"
#include "memory.h"
#include "lang.h"
#include "linux_limits.h"
#include <stdint.h>

#define DIRECT 0xffff800000000000ULL
#define ADDRESS 0x000ffffffffff000ULL
typedef uint64_t pte_t;
static inline void *phys(uint64_t physical) { return (void *)(uintptr_t)(DIRECT + physical); }
extern char boot_pml4[], boot_pdpt[], boot_pd[];   /* boot.S: the kernel's identity map (2 MiB pages) */

static uint64_t saved_cr3;
static unsigned int mmio_indices[32], mmio_count;   /* 2 MiB slots of device registers */
/* Device registers (PCI BARs, the LAPIC) stay supervisor-only and uncached; no process may own their slot. */
int linux_memory_map_mmio(unsigned int base, unsigned int size)
{
    if (!size || base < 0x10000000U || size - 1 > 0xffffffffU - base) return -1;
    unsigned int last = (base + size - 1) >> 21;
    for (unsigned int index = base >> 21; index <= last; index++) {
        unsigned int slot = 0;
        while (slot < mmio_count && mmio_indices[slot] != index) slot++;
        if (slot == mmio_count) {
            if (mmio_count == 32) return -1;
            mmio_indices[mmio_count++] = index;
        }
        pte_t *pd = (pte_t *)boot_pd;   /* 2048 entries for 0..4 GiB */
        pd[index] = ((pte_t)index << 21) | 0x9b;   /* present, writable, 2 MiB, no cache */
    }
    return 0;
}

/* Page table entries of user pages:
 *   present:      frame | PRESENT | USER | WRITE when writable
 *   HELD:         frame | HELD | WRITE?  a page with PROT_NONE (not present)
 *   LAZY:         LAZY | ACCESS? | WRITE? not made yet, zero when first touched
 *   0:            nothing mapped
 * ACCESS marks a lazy page that may be read (any protection but PROT_NONE). */
enum { PTE_PRESENT = 1, PTE_WRITE = 2, PTE_USER = 4, PTE_HELD = 0x200, PTE_LAZY = 0x400,
       PTE_ACCESS = 0x800, USER_PAGE = PTE_PRESENT | PTE_WRITE | PTE_USER };
static LinuxSpace *active;

static void frame_zero(unsigned int frame) { memset(phys(frame), 0, 4096); }
static void frame_copy(unsigned int to, unsigned int from, unsigned int offset, const void *data, unsigned int bytes)
{
    memcpy((char *)phys(to) + offset, data ? data : (const char *)phys(from) + offset, bytes);
}
static void invalidate(const LinuxSpace *space, unsigned int address)
{
    if (space == active) __asm__ volatile("invlpg (%0)" : : "r"((uintptr_t)address) : "memory");
}
static int mmio_slot(unsigned int index)   /* index: address >> 21 */
{
    for (unsigned int i = 0; i < mmio_count; i++) if (mmio_indices[i] == index) return 1;
    return 0;
}
/* Addresses a process may own: its low range, or the high region less devices. */
static int user_address(const LinuxSpace *space, unsigned int address)
{
    if (address >= space->low_base && address < space->low_top) return 1;
    return address >= LINUX_HIGH_BASE && address < LINUX_HIGH_END && !mmio_slot(address >> 21);
}
static int user_pages(const LinuxSpace *space, unsigned int address, unsigned int bytes)
{
    if (!bytes || bytes > 0xffffffffU - address) return 0;
    for (unsigned int page = address & ~4095U; ; page += 4096U) {
        if (!user_address(space, page)) return 0;
        if (page >= ((address + bytes - 1) & ~4095U)) return 1;
    }
}

/* The page directory of one of the process's three private gigabytes. */
static pte_t *directory_of(const LinuxSpace *space, unsigned int address)
{
    pte_t *pml4 = phys(space->directory), *pdpt = phys(pml4[0] & ADDRESS);
    return phys(pdpt[address >> 30] & ADDRESS);
}
/* The page table entry for address; with create, its table is made. */
static pte_t *entry(const LinuxSpace *space, unsigned int address, int create)
{
    if (address >> 30 > 2) return 0;
    pte_t *pde = &directory_of(space, address)[(address >> 21) & 511];
    if (!(*pde & PTE_USER)) {   /* kernel identity, device or nothing: no pages here yet */
        if (!create) return 0;
        unsigned int page = linux_page_alloc(1);
        if (!page) return 0;
        memset(phys(page), 0, 4096);
        *pde = page | USER_PAGE;
    }
    return (pte_t *)phys(*pde & ADDRESS) + ((address >> 12) & 511);
}
static pte_t lookup(const LinuxSpace *space, unsigned int address)
{
    pte_t *pte = entry(space, address, 0);
    return pte ? *pte : 0;
}
static pte_t page_bits(unsigned int prot, int lazy)
{
    pte_t bits = prot & LINUX_PROT_WRITE ? PTE_WRITE : 0;
    if (lazy) return bits | PTE_LAZY | (prot ? PTE_ACCESS : 0);
    return bits | (prot ? PTE_PRESENT | PTE_USER : PTE_HELD);
}
/* A lazy entry gets its zeroed frame, keeping its protection. 0: no memory. */
static int make_page(const LinuxSpace *space, pte_t *pte)
{
    unsigned int frame = linux_page_alloc(0);
    if (!frame) return 0;
    frame_zero(frame);
    *pte = frame | (*pte & PTE_WRITE) | (*pte & PTE_ACCESS ? PTE_PRESENT | PTE_USER : PTE_HELD);
    (void)space;
    return 1;
}
/* Device memory (/dev/fb0) over pages of the running process that mmap
 * just made: they show physical frames from physical on, which are never
 * freed or copied (linux_page_owned). */
int linux_memory_device(unsigned int address, unsigned int size, unsigned int physical, unsigned int prot)
{
    if (!active) return -14;
    for (unsigned int offset = 0; offset < size; offset += 4096U) {
        pte_t *pte = entry(active, address + offset, 0);
        if (!pte || !*pte) return -14;
        if ((*pte & (PTE_PRESENT | PTE_HELD)) && linux_page_owned(*pte & ADDRESS)) linux_page_free(*pte & ADDRESS);
        *pte = ((physical + offset) & ~4095U) | (prot ? PTE_PRESENT | PTE_USER : PTE_HELD) | (prot & LINUX_PROT_WRITE ? PTE_WRITE : 0);
        invalidate(active, address + offset);
    }
    return 0;
}
/* /proc: pages of a space, mapped (any kind) and with a frame. */
void linux_space_usage(const LinuxSpace *space, unsigned int *mapped, unsigned int *resident)
{
    *mapped = *resident = 0;
    if (!space || !space->directory) return;
    for (unsigned int slot = 0; slot < 3; slot++) {
        const pte_t *pd = directory_of(space, slot << 30);
        for (unsigned int index = 0; index < 512; index++) {
            if (!(pd[index] & PTE_USER) || mmio_slot(slot << 9 | index)) continue;
            const pte_t *table = phys(pd[index] & ADDRESS);
            for (unsigned int j = 0; j < 512; j++) {
                if (!table[j]) continue;
                ++*mapped;
                if (table[j] & (PTE_PRESENT | PTE_HELD)) ++*resident;
            }
        }
    }
}
/* /proc maps: the first run of mapped pages at or above *address with one
 * protection (1 read, 2 write), [*address, *end); 0 when nothing is left. */
int linux_space_region(const LinuxSpace *space, unsigned int *address, unsigned int *end, unsigned int *prot)
{
    if (!space || !space->directory) return 0;
    unsigned int page = *address & ~4095U;
    int found = 0;
    for (;;) {
        pte_t bits = 0;
        int table = 0;
        if (page >> 30 < 3) {
            const pte_t *pde = &directory_of(space, page)[(page >> 21) & 511];
            table = (*pde & PTE_USER) != 0;
            if (table && !mmio_slot(page >> 21) && user_address(space, page)) bits = ((const pte_t *)phys(*pde & ADDRESS))[(page >> 12) & 511];
        }
        unsigned int here = !bits ? 0 : 4 | (bits & (PTE_PRESENT | PTE_ACCESS) ? 1 : 0) | (bits & PTE_WRITE ? 2 : 0);
        if (found && here != (*prot | 4)) { *end = page; return 1; }
        if (!found && here) { found = 1; *address = page; *prot = here & 3; }
        if (!found && !table) {   /* no table: the next 2 MiB */
            unsigned int next = (page & ~0x1fffffU) + 0x200000U;
            if (!next) return 0;
            page = next;
            continue;
        }
        if (page == 0xfffff000U) { if (found) *end = 0xfffff000U; return found; }
        page += 4096U;
    }
}
static void release_entry(const LinuxSpace *space, pte_t *pte, unsigned int address)
{
    if ((*pte & (PTE_PRESENT | PTE_HELD)) && linux_page_owned(*pte & ADDRESS)) linux_page_free(*pte & ADDRESS);
    *pte = 0;
    invalidate(space, address);
}
static int map_pages(LinuxSpace *space, unsigned int first, unsigned int count, unsigned int prot, int eager)
{
    for (unsigned int n = 0; n < count; n++) {
        pte_t *pte = entry(space, first + n * 4096U, 1);
        if (!pte) return -12;
        if (*pte) continue;
        *pte = page_bits(prot, 1);
        if (eager && !make_page(space, pte)) { *pte = 0; return -12; }
    }
    return 0;
}
static void unmap_pages(LinuxSpace *space, unsigned int first, unsigned int count)
{
    for (unsigned int n = 0; n < count; n++) {
        unsigned int address = first + n * 4096U;
        pte_t *pte = entry(space, address, 0);
        if (pte && *pte) release_entry(space, pte, address);
        else if (!pte) n |= 511;   /* no table: the rest of these 2 MiB is empty */
    }
}

void linux_memory_begin(void)
{
    saved_cr3 = (uint64_t)(uintptr_t)boot_pml4;
    active = 0;
}
int linux_space_create(LinuxSpace *space, unsigned int low_base, unsigned int low_top)
{
    memset(space, 0, sizeof(*space));
    unsigned int pages[5];   /* PML4, PDPT, three page directories: from the low arena, below 4 GiB */
    for (unsigned int i = 0; i < 5; i++) {
        pages[i] = linux_page_alloc(1);
        if (!pages[i]) { while (i--) linux_page_free(pages[i]); return -12; }
    }
    pte_t *pml4 = phys(pages[0]), *pdpt = phys(pages[1]);
    memcpy(pml4, boot_pml4, 4096);                    /* the direct map and the rest as the kernel has it */
    pml4[0] = pages[1] | 7;                           /* user bit at every level; the 2 MiB kernel entries below stay supervisor-only */
    memcpy(pdpt, boot_pdpt, 4096);
    memset(pdpt + 4, 0, 4096 - 4 * sizeof(pte_t));
    for (unsigned int slot = 0; slot < 3; slot++) {   /* 0..3 GiB: private copies of the identity directories */
        memcpy(phys(pages[2 + slot]), (pte_t *)boot_pd + slot * 512, 4096);
        pdpt[slot] = pages[2 + slot] | 7;
    }
    space->directory = pages[0];
    space->low_base = low_base; space->low_top = low_top;
    unsigned int top = LINUX_HIGH_END;
    while (top > LINUX_HIGH_BASE && mmio_slot((top - 1) >> 21)) top -= 0x200000U;
    space->stack_top = top;
    space->mmap_top = top - LINUX_STACK_SIZE - 4096U;   /* a guard page under the stack */
    return 0;
}
int linux_space_free(const LinuxSpace *space, unsigned int address, unsigned int bytes)
{
    if (!user_pages(space, address, bytes)) return 0;
    for (unsigned int page = address & ~4095U; page - (address & ~4095U) < bytes; page += 4096U)
        if (lookup(space, page)) return 0;
    return 1;
}
unsigned int linux_space_find(const LinuxSpace *space, unsigned int bytes, int top_down)
{
    unsigned int count = (bytes + 4095U) >> 12, run = 0;
    if (!count) return 0;
    unsigned int floor = (space->heap_break + 4095U) & ~4095U;
    if (floor < LINUX_HIGH_BASE || !top_down) floor = LINUX_HIGH_BASE;
    if (top_down) {
        for (unsigned int address = space->mmap_top & ~4095U; address > floor;) {
            address -= 4096U;
            if (!user_address(space, address) || lookup(space, address)) { run = 0; continue; }
            if (++run == count) return address;
        }
        if (floor == LINUX_HIGH_BASE) return 0;
        return linux_space_find(space, bytes, 0);   /* below the heap, then */
    }
    unsigned int start = LINUX_HIGH_BASE;
    for (unsigned int address = LINUX_HIGH_BASE; address < space->mmap_top; address += 4096U) {
        if (!user_address(space, address) || lookup(space, address)) { run = 0; start = address + 4096U; continue; }
        if (++run == count) return start;
    }
    return 0;
}
int linux_space_map(LinuxSpace *space, unsigned int address, unsigned int bytes, unsigned int prot, int eager)
{
    unsigned int first = address & ~4095U;
    if (!user_pages(space, address, bytes)) return -14;
    int error = map_pages(space, first, (address + bytes - first + 4095U) >> 12, prot, eager);
    return error;
}
int linux_space_write(const LinuxSpace *space, unsigned int address, const void *data, unsigned int bytes)
{
    const unsigned char *in = data;
    while (bytes) {
        if (!user_address(space, address)) return -14;
        pte_t *pte = entry(space, address, 0);
        if (!pte || !*pte) return -14;
        if ((*pte & PTE_LAZY) && !make_page(space, pte)) return -12;
        unsigned int part = 4096U - (address & 4095U);
        if (part > bytes) part = bytes;
        frame_copy(*pte & ADDRESS, 0, address & 4095U, in, part);
        address += part; in += part; bytes -= part;
    }
    return 0;
}
int linux_space_clone(LinuxSpace *child, const LinuxSpace *parent)
{
    int error = linux_space_create(child, parent->low_base, parent->low_top);
    if (error) return error;
    child->heap_base = parent->heap_base; child->heap_break = parent->heap_break;
    child->stack_top = parent->stack_top; child->mmap_top = parent->mmap_top;
    for (unsigned int slot = 0; !error && slot < 3; slot++) {
        const pte_t *pd = directory_of(parent, slot << 30);
        for (unsigned int index = 0; !error && index < 512; index++) {
            if (!(pd[index] & PTE_USER)) continue;
            const pte_t *table = phys(pd[index] & ADDRESS);
            for (unsigned int j = 0; j < 512; j++) {
                if (!table[j]) continue;
                pte_t *pte = entry(child, slot << 30 | index << 21 | j << 12, 1);
                if (!pte) { error = -12; break; }
                if (table[j] & PTE_LAZY) { *pte = table[j]; continue; }
                if (!linux_page_owned(table[j] & ADDRESS)) { *pte = table[j]; continue; }   /* the screen: shared */
                unsigned int frame = linux_page_alloc(0);
                if (!frame) { error = -12; break; }
                frame_copy(frame, table[j] & ADDRESS, 0, 0, 4096);
                *pte = frame | (table[j] & 4095U);
            }
        }
    }
    if (error) linux_space_destroy(child);
    return error;
}
void linux_space_destroy(LinuxSpace *space)
{
    if (!space->directory) return;
    if (space == active) linux_memory_leave();
    pte_t *pml4 = phys(space->directory);
    pte_t *pdpt = phys(pml4[0] & ADDRESS);
    for (unsigned int slot = 0; slot < 3; slot++) {
        pte_t *pd = phys(pdpt[slot] & ADDRESS);
        for (unsigned int index = 0; index < 512; index++) {
            if (!(pd[index] & PTE_USER)) continue;
            pte_t *table = phys(pd[index] & ADDRESS);
            for (unsigned int j = 0; j < 512; j++)
                if ((table[j] & (PTE_PRESENT | PTE_HELD)) && linux_page_owned(table[j] & ADDRESS)) linux_page_free(table[j] & ADDRESS);
            linux_page_free((unsigned int)(pd[index] & ADDRESS));
        }
        linux_page_free((unsigned int)(pdpt[slot] & ADDRESS));
    }
    linux_page_free((unsigned int)(pml4[0] & ADDRESS));
    linux_page_free(space->directory);
    space->directory = 0;
}
void linux_space_activate(LinuxSpace *space)
{
    active = space;
    __asm__ volatile("mov %0, %%cr3" : : "r"((uint64_t)space->directory) : "memory");
}
void linux_memory_leave(void)
{
    active = 0;
    __asm__ volatile("mov %0, %%cr3" : : "r"(saved_cr3) : "memory");
}

int linux_memory_fault(unsigned int address, int write)
{
    if (!active || !user_address(active, address)) return 0;
    pte_t *pte = entry(active, address, 0);
    if (!pte || !(*pte & PTE_LAZY) || !(*pte & PTE_ACCESS) || (write && !(*pte & PTE_WRITE))) return 0;
    if (!make_page(active, pte)) return 0;
    invalidate(active, address);
    return 1;
}

unsigned int linux_memory_brk(unsigned int requested)
{
    LinuxSpace *space = active;
    if (requested < space->heap_base) return space->heap_break;
    unsigned int end = (space->heap_break + 4095U) & ~4095U, wanted = (requested + 4095U) & ~4095U;
    if (wanted < requested) return space->heap_break;
    if (wanted > end) {
        if (!linux_space_free(space, end, wanted - end)) return space->heap_break;   /* a mapping above the heap */
        if (map_pages(space, end, (wanted - end) >> 12, LINUX_PROT_READ | LINUX_PROT_WRITE, 0)) {
            unmap_pages(space, end, (wanted - end) >> 12);
            return space->heap_break;
        }
    } else if (wanted < end) unmap_pages(space, wanted, (end - wanted) >> 12);
    space->heap_break = requested;
    return requested;
}

enum { MAP_FIXED = 0x10, MAP_FIXED_NOREPLACE = 0x100000 };
int linux_memory_map(unsigned int address, unsigned int size, unsigned int protection,
                     unsigned int flags, int eager)
{
    LinuxSpace *space = active;
    if (!size || size > 0xfffff000U) return -22;
    unsigned int bytes = (size + 4095U) & ~4095U;
    protection &= 7U;
    if (flags & (MAP_FIXED | MAP_FIXED_NOREPLACE)) {
        if (address & 4095U) return -22;
        if (!user_pages(space, address, bytes)) return -12;
        if (!linux_space_free(space, address, bytes)) {
            if (flags & MAP_FIXED_NOREPLACE) return -17;   /* EEXIST */
            unmap_pages(space, address, bytes >> 12);
        }
    } else if (!address || (address & 4095U) || !linux_space_free(space, address, bytes)) {
        address = linux_space_find(space, bytes, 1);
        if (!address) return -12;
    }
    if (map_pages(space, address, bytes >> 12, protection, eager)) {
        unmap_pages(space, address, bytes >> 12);
        return -12;
    }
    return (int)address;
}

int linux_memory_unmap(unsigned int address, unsigned int size)
{
    if ((address & 4095U) || !size || size > 0xffffffffU - address) return -22;
    unsigned int count = (size + 4095U) >> 12;
    for (unsigned int n = 0; n < count; n++) {
        unsigned int page = address + n * 4096U;
        if (!user_address(active, page)) continue;
        pte_t *pte = entry(active, page, 0);
        if (pte && *pte) release_entry(active, pte, page);
    }
    return 0;
}

int linux_memory_protect(unsigned int address, unsigned int size, unsigned int protection)
{
    LinuxSpace *space = active;
    protection &= ~0x03000000U;   /* PROT_GROWSDOWN/GROWSUP */
    if ((address & 4095U) || (protection & ~7U)) return -22;
    if (!size) return 0;
    unsigned int count = (size + 4095U) >> 12;
    if (!user_pages(space, address, count * 4096U)) return -12;
    for (unsigned int n = 0; n < count; n++) if (!lookup(space, address + n * 4096U)) return -12;
    for (unsigned int n = 0; n < count; n++) {
        unsigned int page = address + n * 4096U;
        pte_t *pte = entry(space, page, 0);
        if (*pte & PTE_LAZY) *pte = page_bits(protection, 1);
        else *pte = (*pte & ADDRESS) | page_bits(protection, 0);
        invalidate(space, page);
    }
    return 0;
}

/* mremap: shrink in place, grow in place when the pages after are free, else
 * (MREMAP_MAYMOVE) move the page table entries to a free range. */
int linux_memory_remap(unsigned int address, unsigned int old_size, unsigned int new_size,
                       unsigned int flags, unsigned int new_address)
{
    LinuxSpace *space = active;
    enum { MAYMOVE = 1, FIXED = 2 };
    if ((address & 4095U) || !new_size || (flags & ~3U) || ((flags & FIXED) && !(flags & MAYMOVE))) return -22;
    unsigned int old_bytes = (old_size + 4095U) & ~4095U, new_bytes = (new_size + 4095U) & ~4095U;
    if (!old_bytes || !user_pages(space, address, old_bytes)) return -14;
    for (unsigned int n = 0; n < old_bytes >> 12; n++) if (!lookup(space, address + n * 4096U)) return -14;
    if (!(flags & FIXED)) {
        if (new_bytes <= old_bytes) {
            unmap_pages(space, address + new_bytes, (old_bytes - new_bytes) >> 12);
            return (int)address;
        }
        pte_t last = lookup(space, address + old_bytes - 4096U);
        unsigned int prot = (last & PTE_WRITE ? LINUX_PROT_WRITE : 0) |
                            (last & (PTE_PRESENT | PTE_ACCESS) ? LINUX_PROT_READ : 0);
        if (linux_space_free(space, address + old_bytes, new_bytes - old_bytes)) {
            if (map_pages(space, address + old_bytes, (new_bytes - old_bytes) >> 12, prot, 0)) return -12;
            return (int)address;
        }
        if (!(flags & MAYMOVE)) return -12;
        new_address = linux_space_find(space, new_bytes, 1);
        if (!new_address) return -12;
    } else {
        if ((new_address & 4095U) || !user_pages(space, new_address, new_bytes) ||
            (new_address < address + old_bytes && address < new_address + new_bytes)) return -22;
        unmap_pages(space, new_address, new_bytes >> 12);
    }
    unsigned int moved = old_bytes < new_bytes ? old_bytes : new_bytes;
    for (unsigned int n = 0; n < new_bytes >> 12; n++) {
        pte_t *to = entry(space, new_address + n * 4096U, 1);
        if (!to) return -12;   /* tables are made before anything moves: nothing lost */
    }
    pte_t last = lookup(space, address + old_bytes - 4096U);
    for (unsigned int n = 0; n < new_bytes >> 12; n++) {
        pte_t *to = entry(space, new_address + n * 4096U, 0);
        if (n < moved >> 12) {
            pte_t *from = entry(space, address + n * 4096U, 0);
            *to = *from; *from = 0;
            invalidate(space, address + n * 4096U);
        } else *to = (last & (PTE_WRITE | PTE_ACCESS)) | PTE_LAZY |
                     (last & PTE_PRESENT ? PTE_ACCESS : 0);
    }
    unmap_pages(space, address, old_bytes >> 12);   /* the rest when shrinking */
    return (int)new_address;
}

/* The running process may be touched there: lazy pages are made now, and
 * PROT_NONE pages refuse (EFAULT for the system call). */
int linux_user_range(unsigned int address, unsigned int size)
{
    if (!active) return 0;
    if (!size) return user_address(active, address);
    if (size > 0xffffffffU - address) return 0;
    for (unsigned int page = address & ~4095U; ; page += 4096U) {
        if (!user_address(active, page)) return 0;
        pte_t *pte = entry(active, page, 0);
        if (!pte || !*pte || (*pte & PTE_HELD)) return 0;
        if (*pte & PTE_LAZY) {
            if (!(*pte & PTE_ACCESS) || !make_page(active, pte)) return 0;
            invalidate(active, page);
        }
        if (page >= ((address + size - 1) & ~4095U)) return 1;
    }
}

/* mincore: 1 for each page that is there, 0 for one not made yet; -12 when
 * part of the range is not mapped at all. */
int linux_memory_resident(unsigned int address, unsigned int size, unsigned char *out)
{
    if ((address & 4095U) || !active) return -22;
    unsigned int count = (size + 4095U) >> 12;
    if (!count) return 0;
    if (!user_pages(active, address, count * 4096U)) return -12;
    for (unsigned int n = 0; n < count; n++) {
        pte_t pte = lookup(active, address + n * 4096U);
        if (!pte) return -12;
        out[n] = pte & PTE_PRESENT ? 1 : 0;
    }
    return 0;
}

/* The direct map shows every frame whatever the process hides: nothing is shadowed. */
int linux_memory_shadows(unsigned int start, unsigned int bytes) { (void)start; (void)bytes; return 0; }
void linux_memory_physical_copy(void *to, const void *from, unsigned int bytes, int from_physical)
{
    if (from_physical) memcpy(to, phys((uintptr_t)from), bytes);
    else memcpy(phys((uintptr_t)to), from, bytes);
}
