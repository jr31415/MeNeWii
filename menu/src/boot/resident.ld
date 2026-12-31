/* The patcher's part that stays with the game: everything in one piece, the hook first. It runs at
   whatever address it is put (build.sh checks: linked for two, BUILT_AT, it comes out the same). It has
   no data of its own: the booter would not set it up. */
OUTPUT_FORMAT("elf32-powerpc")
ENTRY(hook)
SECTIONS
{
    . = BUILT_AT;
    .text : { KEEP(*(.text.hook)) *(.text*) *(.rodata*) }
    .data : { *(.data*) *(.sdata*) *(.sdata2*) *(.got*) *(.bss*) *(.sbss*) *(COMMON) }
    ASSERT(SIZEOF(.data) == 0, "the resident part must have no data")
    ASSERT(. - BUILT_AT <= 0x2000 - 4, "the resident part has outgrown kCodeRoom")
    /DISCARD/ : { *(.comment) *(.gnu.attributes) *(.eh_frame*) }
}
