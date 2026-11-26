ENTRY(_start)

SECTIONS
{
    . = 1M;

    .text :
    {
        KEEP(*(.multiboot))
        *(.text.boot)
        *(.text*)
    }

    .rodata ALIGN(4K) :
    {
        *(.rodata*)
    }

    .data ALIGN(4K) :
    {
        *(.data*)
    }

    .bss ALIGN(4K) :
    {
        *(COMMON)
        *(.bss*)
    }
    ASSERT(. <= 0x01000000, "Kernel overlaps application arena")
    .app_arena 0x01000000 (NOLOAD) :
    {
        . += 0x00400000;
    }
    /* With the 16..20 MiB arena: page tables and pages of Linux processes
     * (linux_pages.c), free while no native program owns the arena. */
    .task_arena 0x01400000 (NOLOAD) :
    {
        . += 0x00c00000;
    }
}
