#include "elf_format.h"
#include "linux_limits.h"

typedef struct {
    uint8_t ident[16];
    uint16_t type, machine;
    uint32_t version, entry, phoff, shoff, flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
} Header;
typedef struct {
    uint32_t type, offset, vaddr, paddr, filesz, memsz, flags, align;
} ProgramHeader;
_Static_assert(sizeof(Header) == 52, "ELF32 header size");
_Static_assert(sizeof(ProgramHeader) == 32, "ELF32 program header size");

/* Copy bytes instead of dereferencing potentially unaligned file structures. */
static void copy(void *out, const void *in, unsigned int n)
{
    unsigned char *d = out;
    const unsigned char *s = in;
    while (n--) *d++ = *s++;
}
/* Linux programs: segments below 2 GiB must start at 32 MiB (the kernel and
 * page tables live below), others belong in the high region. */
static const char *linux_plan(const Header *h, const void *data, unsigned int size, ElfPlan *plan)
{
    plan->dynamic = h->type == 3;
    uint32_t lowest = 0xffffffffU, end = 0, low_lowest = 0xffffffffU, low_end = 0;
    int executable_entry = 0;
    for (unsigned int i = 0; i < h->phnum; i++) {
        ProgramHeader p;
        copy(&p, (const unsigned char *)data + h->phoff + i * sizeof(p), sizeof(p));
        if (p.type == 3) {   /* PT_INTERP: a zero-terminated path */
            if (plan->interp_size || p.filesz < 2 || p.filesz > 256 || p.offset > size ||
                p.filesz > size - p.offset || ((const char *)data)[p.offset + p.filesz - 1])
                return "invalid ELF interpreter path";
            plan->interp_offset = p.offset; plan->interp_size = p.filesz;
            continue;
        }
        if (p.type == 7 && (p.filesz > p.memsz || p.offset > size || p.filesz > size - p.offset))
            return "invalid ELF TLS file range";
        if (p.type != 1) continue;   /* DYNAMIC, NOTE, PHDR, TLS, GNU_*: for ld.so and libc */
        if (p.filesz > p.memsz || p.offset > size || p.filesz > size - p.offset)
            return "invalid segment file range";
        if (p.align > 1 && ((p.align & (p.align - 1)) ||
            ((p.vaddr & (p.align - 1)) != (p.offset & (p.align - 1)))))
            return "invalid segment alignment";
        if ((p.vaddr & 4095U) != (p.offset & 4095U)) return "invalid segment alignment";
        if (!p.memsz) continue;
        if (p.memsz > 0xffffffffU - p.vaddr) return "segment outside application memory";
        if (plan->count == ELF_MAX_SEGMENTS) return "too many load segments";
        for (unsigned int j = 0; j < plan->count; j++) {
            const ElfSegment *s = &plan->segments[j];
            if (p.vaddr < s->address + s->memory_size && s->address < p.vaddr + p.memsz)
                return "overlapping load segments";
        }
        unsigned int table_size = h->phnum * sizeof(ProgramHeader);
        if (h->phoff >= p.offset && h->phoff - p.offset <= p.filesz &&
            table_size <= p.filesz - (h->phoff - p.offset))
            plan->phdr = p.vaddr + h->phoff - p.offset;
        ElfSegment *s = &plan->segments[plan->count++];
        s->offset = p.offset; s->address = p.vaddr;
        s->file_size = p.filesz; s->memory_size = p.memsz; s->flags = p.flags;
        if ((p.flags & 1) && h->entry >= p.vaddr && h->entry - p.vaddr < p.filesz)
            executable_entry = 1;
        if (p.vaddr < lowest) lowest = p.vaddr;
        if (p.vaddr + p.memsz > end) end = p.vaddr + p.memsz;
        if (!plan->dynamic && p.vaddr < LINUX_HIGH_BASE) {
            if (p.vaddr < 0x02000000U || p.vaddr + p.memsz > LINUX_HIGH_BASE)
                return "segment outside application memory";
            if (p.vaddr < low_lowest) low_lowest = p.vaddr;
            if (p.vaddr + p.memsz > low_end) low_end = p.vaddr + p.memsz;
        } else if (!plan->dynamic && p.vaddr + p.memsz > LINUX_HIGH_END)
            return "segment outside application memory";
    }
    if (!plan->count || !executable_entry) return "entry is not inside executable file data";
    plan->first = lowest & ~4095U;
    plan->span = ((end + 4095U) & ~4095U) - plan->first;
    if (plan->dynamic && plan->span > 0x20000000U) return "segment outside application memory";
    if (low_end) {
        plan->low_base = low_lowest & ~0x003fffffU;
        plan->low_top = (low_end + 0x003fffffU) & ~0x003fffffU;
    }
    plan->entry = h->entry;
    return 0;
}
const char *elf_validate(const void *data, unsigned int size, ElfPlan *plan)
{
    Header h;
    if (!plan) return "missing load plan";
    for (unsigned char *q = (unsigned char *)plan; q < (unsigned char *)(plan + 1); q++) *q = 0;
    if (!data || size < sizeof(h)) return "truncated ELF header";
    copy(&h, data, sizeof(h));
    if (h.ident[0] != 0x7f || h.ident[1] != 'E' || h.ident[2] != 'L' || h.ident[3] != 'F')
        return "not an ELF file";
    if (h.ident[4] != 1) return "ELF64 is unsupported; use an ELF32 i386 program";
    if (h.ident[5] != 1) return "big-endian ELF is unsupported";
    if ((h.type != 2 && h.type != 3) || h.machine != 3 || h.ident[6] != 1 || h.version != 1 ||
        h.ehsize != sizeof(h) || h.flags)
        return "requires an ELF32 i386 program";
    if (!h.phnum || h.phnum > 64 || h.phentsize != sizeof(ProgramHeader) ||
        h.phoff > size || h.phnum > (size - h.phoff) / sizeof(ProgramHeader))
        return "invalid program header table";
    plan->phoff = h.phoff; plan->phnum = h.phnum;
    if (h.ident[7] == 255 && (h.ident[8] == BARNIX_APP_ABI || (h.ident[8] >= 7 && h.ident[8] < BARNIX_APP_ABI))) plan->legacy = 1;
    else if ((h.ident[7] != 0 && h.ident[7] != 3) || h.ident[8])
        return "unsupported ELF OS/ABI or ABI version";
    if (!plan->legacy) return linux_plan(&h, data, size, plan);
    if (h.type != 2 || h.phnum > ELF_MAX_SEGMENTS) return "requires static ELF32 i386 ET_EXEC";
    plan->base = APP_LOAD_MIN;
    plan->stack_top = APP_STACK_TOP;
    uint32_t load_end = APP_STACK_TOP - APP_STACK_SIZE;
    int executable_entry = 0;
    for (unsigned int i = 0; i < h.phnum; i++)
    {
        ProgramHeader p;
        copy(&p, (const unsigned char *)data + h.phoff + i * sizeof(p), sizeof(p));
        if (p.type == 2 || p.type == 3)
            return "ELF interpreter/dynamic linking is not implemented";
        if (p.type == 7) {
            if (p.filesz > p.memsz || p.offset > size || p.filesz > size - p.offset)
                return "invalid ELF TLS file range";
            continue;
        }
        if (p.type != 1)
        {
            if (p.type != 0 && p.type != 4 && p.type != 6 &&
                p.type != 0x6474e550 && p.type != 0x6474e551 &&
                p.type != 0x6474e552 && p.type != 0x6474e553)
                return "unsupported program header";
            continue;
        }
        if (p.filesz > p.memsz || p.offset > size || p.filesz > size - p.offset)
            return "invalid segment file range";
        if (p.align > 1 && ((p.align & (p.align - 1)) ||
            ((p.vaddr & (p.align - 1)) != (p.offset & (p.align - 1)))))
            return "invalid segment alignment";
        if (!p.memsz) continue;
        if (p.vaddr < plan->base || p.vaddr >= load_end ||
            p.memsz > load_end - p.vaddr)
            return "segment outside application memory";
        for (unsigned int j = 0; j < plan->count; j++)
        {
            const ElfSegment *s = &plan->segments[j];
            if (p.vaddr < s->address + s->memory_size && s->address < p.vaddr + p.memsz)
                return "overlapping load segments";
        }
        unsigned int table_size = h.phnum * sizeof(ProgramHeader);
        if (h.phoff >= p.offset && h.phoff - p.offset <= p.filesz &&
            table_size <= p.filesz - (h.phoff - p.offset))
            plan->phdr = p.vaddr + h.phoff - p.offset;
        ElfSegment *s = &plan->segments[plan->count++];
        s->offset = p.offset; s->address = p.vaddr;
        s->file_size = p.filesz; s->memory_size = p.memsz; s->flags = p.flags;
        if ((p.flags & 1) && h.entry >= p.vaddr && h.entry - p.vaddr < p.filesz)
            executable_entry = 1;
    }
    if (!plan->count || !executable_entry) return "entry is not inside executable file data";
    plan->entry = h.entry;
    return 0;
}
