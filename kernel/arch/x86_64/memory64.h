#ifndef ARCH_X86_64_MEMORY64_H
#define ARCH_X86_64_MEMORY64_H
#include <stdint.h>
#include "multiboot.h"

/* All RAM of the Multiboot map, also above 4 GiB, in 4 KiB pages. The
 * kernel reaches any physical page through the direct map at DIRECT_BASE;
 * the first 4 GiB also stay identity-mapped (kernel image, MMIO, 32-bit
 * programs). */
#define PAGE_SIZE 4096ULL
#define DIRECT_BASE 0xffff800000000000ULL

/* Page table entry bits. */
#define PTE_PRESENT 0x1ULL
#define PTE_WRITE   0x2ULL
#define PTE_USER    0x4ULL
#define PTE_LARGE   0x80ULL
#define PTE_ADDRESS 0x000ffffffffff000ULL

/* Reads the memory map, reserves the kernel and GRUB's data, builds the
 * direct map: 0, or -1 when there is no usable map. */
int memory64_init(const MultibootInfo *info);
uint64_t memory64_free_pages(void);
uint64_t memory64_total_pages(void);   /* usable RAM in the map */
uint64_t memory64_highest(void);       /* end of the highest usable range */

/* One zeroed page: its physical address, or 0 when RAM is exhausted.
 * phys_alloc_above takes the lowest free page at or above minimum. */
uint64_t phys_alloc(void);
uint64_t phys_alloc_above(uint64_t minimum);
void phys_free(uint64_t page);
void *phys_to_virt(uint64_t physical);

/* Address spaces: a PML4 (physical) sharing the kernel's mappings. */
uint64_t paging_kernel_space(void);
uint64_t paging_new_space(void);
/* Maps size bytes at virt to phys (4 KiB aligned) with flags: 0, or -1
 * when page tables cannot be allocated or a 2 MiB page is in the way. */
int paging_map(uint64_t space, uint64_t virt, uint64_t phys, uint64_t size, uint64_t flags);
void paging_unmap(uint64_t space, uint64_t virt, uint64_t size);
/* Physical address behind virt in space, or (uint64_t)-1 when unmapped. */
uint64_t paging_lookup(uint64_t space, uint64_t virt);
void paging_switch(uint64_t space);
#endif
