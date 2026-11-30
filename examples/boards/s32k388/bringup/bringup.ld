/*
 * S32K388 bring-up image: everything in shared SRAM (loaded by Renode),
 * stacks and per-core data in DTCM, which every core sees at 0x20000000.
 */

ENTRY(reset_handler)

MEMORY
{
    sram (rwx) : ORIGIN = 0x20400000, LENGTH = 768K
    dtcm (rw)  : ORIGIN = 0x20000000, LENGTH = 64K
}

SECTIONS
{
    /* VTOR needs the table aligned to its size rounded up: 256 vectors -> 1 KB */
    .vectors : ALIGN(1024)
    {
        __vectors = .;
        KEEP(*(.vectors))
    } >sram

    .text   : { *(.text .text.*) *(.rodata .rodata.*) } >sram
    .data   : { *(.data .data.*) } >sram

    .bss (NOLOAD) : ALIGN(4)
    {
        __bss_start = .;
        *(.bss .bss.*) *(COMMON)
        . = ALIGN(4);
        __bss_end = .;
    } >sram

    /* Per core: each core clears/initialises its own copy */
    .dtcm (NOLOAD) : { *(.dtcm .dtcm.*) } >dtcm

    __stack_top = ORIGIN(dtcm) + LENGTH(dtcm);
}
