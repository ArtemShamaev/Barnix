/* Physical pages for Linux processes: see linux_pages.h. One bitmap in kernel
 * memory covers every range (a bit per page, set = used): a chunk's own bytes
 * may hide behind the active process window, so it never holds its bitmap. */
#include <stdint.h>
#include "linux_pages.h"
#include "memory.h"
#include "barnix.h"

enum { CHUNKS = 8, LOW_PAGES = (LINUX_PAGES_LOW_END - LINUX_PAGES_LOW_BASE) >> 12,
       BITMAP_PAGES = LOW_PAGES + (0x80000000U >> 12) };   /* RAM ends at 2 GiB (memory.c) */
typedef struct { unsigned int base, pages, offset, used, hint, kept; } Chunk;
static unsigned char bitmap[BITMAP_PAGES / 8];
static Chunk chunks[CHUNKS] = {{LINUX_PAGES_LOW_BASE, LOW_PAGES, 0, 0, 0, 1}};   /* 0: the low arena */
static unsigned int count = 1;

/* RAM the kernel's blocks skipped (memory_linux_spare) is Linux's for good. */
void linux_pages_spare(void)
{
    unsigned int base, bytes;
    if (count == CHUNKS || memory_linux_spare(&base, &bytes)) return;
    Chunk *last = &chunks[count - 1];
    unsigned int offset = last->offset + last->pages;
    bytes &= ~0x7fffU;
    if (bytes > (BITMAP_PAGES - offset) << 12) bytes = (BITMAP_PAGES - offset) << 12;
    if (bytes < (1U << 20)) return;
    /* Kept chunks sit below the returnable ones: insert it right after the low arena. */
    for (unsigned int i = count; i > 1; i--) chunks[i] = chunks[i - 1];
    chunks[1] = (Chunk){base, bytes >> 12, offset, 0, 0, 2};   /* kept 2: for good */
    count++;
    memset(bitmap + offset / 8, 0, (bytes >> 12) / 8);
}
int linux_pages_reserve(unsigned int bytes, int keep)
{
    linux_pages_spare();
    Chunk *last = &chunks[count - 1];
    unsigned int offset = last->offset + last->pages;
    bytes &= ~0x7fffU;   /* whole bitmap bytes */
    if (bytes > (BITMAP_PAGES - offset) << 12) bytes = (BITMAP_PAGES - offset) << 12;
    if (count == CHUNKS || bytes < (1U << 20)) return -12;
    void *block = memory_kernel_alloc(bytes);
    if (!block) return -12;
    chunks[count++] = (Chunk){(unsigned int)(uintptr_t)block, bytes >> 12, offset, 0, 0, keep != 0};
    memset(bitmap + offset / 8, 0, (bytes >> 12) / 8);
    return 0;
}
int linux_pages_kept(void)
{
    for (unsigned int i = 1; i < count; i++) if (chunks[i].kept == 1) return 1;
    return 0;
}
void linux_pages_keep(int keep)
{
    for (unsigned int i = 1; i < count; i++) if (chunks[i].kept != 2) chunks[i].kept = keep != 0;
}
int linux_pages_release(void)
{
    while (count > 1) {
        Chunk *c = &chunks[count - 1];
        if (c->kept || c->used || memory_kernel_free((void *)(uintptr_t)c->base, c->pages << 12)) break;
        count--;
    }
    int left = 0;
    for (unsigned int i = 1; i < count; i++) if (!chunks[i].kept) left++;
    return left;
}

static unsigned int take(Chunk *c)
{
    if (c->used == c->pages) return 0;
    for (unsigned int n = 0, i = c->hint; n < c->pages; n++, i++) {
        if (i == c->pages) i = 0;
        unsigned int bit = c->offset + i;
        if (!(bit & 7) && bitmap[bit >> 3] == 0xff && c->pages - i >= 8) { i += 7; n += 7; continue; }
        if (bitmap[bit >> 3] & (1U << (bit & 7))) continue;
        bitmap[bit >> 3] |= 1U << (bit & 7);
        c->used++; c->hint = i + 1 == c->pages ? 0 : i + 1;
        return c->base + (i << 12);
    }
    return 0;
}
unsigned int linux_page_alloc(int table)
{
    unsigned int page;
    if (!table)
        for (unsigned int i = count - 1; i >= 1; i--) if ((page = take(&chunks[i]))) return page;
    return take(&chunks[0]);
}
void linux_page_free(unsigned int page)
{
    for (unsigned int i = 0; i < count; i++) {
        Chunk *c = &chunks[i];
        if (page < c->base || page - c->base >= c->pages << 12) continue;
        unsigned int bit = c->offset + ((page - c->base) >> 12);
        if (!(bitmap[bit >> 3] & (1U << (bit & 7)))) panic("Linux page freed twice");
        bitmap[bit >> 3] &= ~(1U << (bit & 7));
        c->used--;
        return;
    }
    panic("Linux page outside the page pool");
}
/* /proc/meminfo: bytes of all chunks and of the pages in use. */
void linux_pages_usage(unsigned int *total, unsigned int *used)
{
    *total = *used = 0;
    for (unsigned int i = 0; i < count; i++) { *total += chunks[i].pages << 12; *used += chunks[i].used << 12; }
}
/* Whether page is one of the pool's (device memory mapped into a process is not). */
int linux_page_owned(unsigned int page)
{
    for (unsigned int i = 0; i < count; i++)
        if (page >= chunks[i].base && page - chunks[i].base < chunks[i].pages << 12) return 1;
    return 0;
}
