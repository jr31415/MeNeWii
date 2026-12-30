/* The patcher's part that stays with the game: everything in one piece at kCodeAt (resident.h), the
   hook first. It has no data of its own: the booter would not set it up. */
OUTPUT_FORMAT("elf32-powerpc")
ENTRY(hook)
MEMORY { low (rwx) : ORIGIN = 0x80001810, LENGTH = 0x80002FFC - 0x80001810 }
SECTIONS
{
    .text : { KEEP(*(.text.hook)) *(.text*) *(.rodata*) } > low
    .data : { *(.data*) *(.sdata*) *(.sdata2*) *(.got*) *(.bss*) *(.sbss*) *(COMMON) } > low
    ASSERT(SIZEOF(.data) == 0, "the resident part must have no data")
    /DISCARD/ : { *(.comment) *(.gnu.attributes) *(.eh_frame*) }
}
