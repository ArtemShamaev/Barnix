#ifndef ELF_FORMAT_H
#define ELF_FORMAT_H
#include <stdint.h>
#include "app_abi.h"

#define ELF_MAX_SEGMENTS 32

typedef struct {
    uint32_t offset, address, file_size, memory_size, flags;
} ElfSegment;
/* Linux programs: ET_EXEC at fixed addresses (low = the 4 MiB aligned range
 * below 2 GiB they need, or 0) or ET_DYN (PIE, ld.so) anywhere: span is then
 * the bytes from the first page of the lowest segment (first). An interpreter
 * path (PT_INTERP) is interp_size bytes at interp_offset, zero included.
 * Legacy Barnix programs: base and stack_top of their window. */
typedef struct {
    uint32_t entry, count, dynamic;
    uint32_t base, stack_top, phoff, phnum, phdr, legacy;
    uint32_t first, span, low_base, low_top, interp_offset, interp_size;
    ElfSegment segments[ELF_MAX_SEGMENTS];
} ElfPlan;

/* Returns zero on success, otherwise a diagnostic string. No memory writes
 * outside plan occur until all ELF headers and load ranges are validated. */
const char *elf_validate(const void *data, unsigned int size, ElfPlan *plan);
#endif
