#ifndef BARNIX_LINUX_LIMITS_H
#define BARNIX_LINUX_LIMITS_H

/* Linux processes own the addresses from 2 GiB to 3 GiB, above all RAM the
 * kernel maps (memory.c stops at 2 GiB): stack, heap, mmap, PIE programs and
 * shared libraries live there. A program linked at a fixed lower address
 * (0x08048000) also gets the 4 MiB pieces its segments need. PCI drivers keep
 * their registers out of the first 256 MiB (storage_pci.c), the old "large
 * window" of static GCC, which now is just the bottom of this region. */
#define LINUX_LARGE_BASE 0x80000000U
#define LINUX_LARGE_ARENA_SIZE 0x10000000U
#define LINUX_HIGH_BASE 0x80000000U
#define LINUX_HIGH_END 0xC0000000U
#define LINUX_STACK_SIZE 0x00800000U   /* 8 MiB, pages only where touched */
#define LINUX_LARGE_STACK_SIZE LINUX_STACK_SIZE

#endif
