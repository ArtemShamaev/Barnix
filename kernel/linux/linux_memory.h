#ifndef BARNIX_LINUX_MEMORY_H
#define BARNIX_LINUX_MEMORY_H
#include "linux_limits.h"
int linux_memory_map_mmio(unsigned int base, unsigned int size);
/* One process's address space: its own page directory over the shared kernel
 * identity map, with user pages in [low_base, low_top) (a program linked
 * below 2 GiB) and anywhere in the high region (linux_limits.h). Pages appear
 * when first touched; see linux_memory.c for the page table encoding. */
typedef struct {
    unsigned int directory;   /* physical; 0 = none */
    unsigned int low_base, low_top;
    unsigned int heap_base, heap_break;
    unsigned int stack_top, mmap_top;
} LinuxSpace;
enum { LINUX_PROT_READ = 1, LINUX_PROT_WRITE = 2, LINUX_PROT_EXEC = 4 };
/* Saves the kernel's paging state for linux_memory_leave (once per launch). */
void linux_memory_begin(void);
/* An empty space; low_base..low_top (4 MiB aligned, below 2 GiB) may be 0. */
int linux_space_create(LinuxSpace *space, unsigned int low_base, unsigned int low_top);
/* Free pages [address, address + bytes) of the space: 1 if all are unused. */
int linux_space_free(const LinuxSpace *space, unsigned int address, unsigned int bytes);
/* Highest (top_down) or lowest free run of bytes in the high region. */
unsigned int linux_space_find(const LinuxSpace *space, unsigned int bytes, int top_down);
/* Zeroed pages over [address, address + bytes) with prot, made now (eager)
 * or when first touched; pages already there are kept. -12 or -14. */
int linux_space_map(LinuxSpace *space, unsigned int address, unsigned int bytes, unsigned int prot, int eager);
/* Kernel bytes into the space (any protection), -14 where nothing is mapped. */
int linux_space_write(const LinuxSpace *space, unsigned int address, const void *data, unsigned int bytes);
/* A copy of every page of parent, or -12. */
int linux_space_clone(LinuxSpace *child, const LinuxSpace *parent);
/* /dev/fb0: physical frames over just mapped pages of the running process. */
int linux_memory_device(unsigned int address, unsigned int size, unsigned int physical, unsigned int prot);
/* /proc: pages mapped and resident; runs of one protection (1 read, 2 write). */
void linux_space_usage(const LinuxSpace *space, unsigned int *mapped, unsigned int *resident);
int linux_space_region(const LinuxSpace *space, unsigned int *address, unsigned int *end, unsigned int *prot);
/* Frees all its pages. Never the active space while paging is on. */
void linux_space_destroy(LinuxSpace *space);
/* Paging on with this space; system calls work on it until the next one. */
void linux_space_activate(LinuxSpace *space);
/* The running process may be touched there (pages are made as needed). */
int linux_user_range(unsigned int address, unsigned int size);
/* A page fault of the running process at address: 1 when the page now
 * exists and the access may be retried, 0 for SIGSEGV. */
int linux_memory_fault(unsigned int address, int write);
/* Paging as before linux_memory_begin (no process space). */
void linux_memory_leave(void);
unsigned int linux_memory_brk(unsigned int requested);
int linux_memory_protect(unsigned int address, unsigned int size, unsigned int protection);
/* mmap of the running process without a file; the caller fills file data. */
int linux_memory_map(unsigned int address, unsigned int size, unsigned int protection,
                     unsigned int flags, int eager);
int linux_memory_unmap(unsigned int address, unsigned int size);
int linux_memory_resident(unsigned int address, unsigned int size, unsigned char *out);
int linux_memory_remap(unsigned int address, unsigned int old_size, unsigned int new_size,
                       unsigned int flags, unsigned int new_address);
#endif
