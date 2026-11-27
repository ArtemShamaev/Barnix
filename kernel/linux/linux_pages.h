#ifndef BARNIX_LINUX_PAGES_H
#define BARNIX_LINUX_PAGES_H
/* Physical 4 KiB pages for Linux processes. The 16..32 MiB arena (free while
 * Linux programs run: a native caller's arena sits in its swap memory) is
 * always there and alone holds page tables, so the kernel reaches them through
 * its identity map whatever process window is active. Larger chunks come from
 * memory_kernel_alloc for program data. */
#define LINUX_PAGES_LOW_BASE 0x01000000U
#define LINUX_PAGES_LOW_END 0x02000000U
/* A chunk of bytes of kernel memory more, or -12. Kept chunks (Happy Gouse's
 * compiler reservation) stay until linux_pages_keep(0). */
int linux_pages_reserve(unsigned int bytes, int keep);
int linux_pages_kept(void);
/* The RAM kernel blocks skipped over (memory.c) joins the pages, also when no chunk fits. */
void linux_pages_spare(void);
void linux_pages_keep(int keep);
/* Gives back the newest chunks that are not kept; 0 when none is left. */
int linux_pages_release(void);
/* A page (not zeroed) or 0. table: from the low arena only. */
unsigned int linux_page_alloc(int table);
void linux_page_free(unsigned int page);
int linux_page_owned(unsigned int page);
void linux_pages_usage(unsigned int *total, unsigned int *used);
#endif
