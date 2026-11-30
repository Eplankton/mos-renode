/*
 * NXP S32K388: code in program flash, data in the shared SRAM, the main
 * (interrupt) stack in DTCM. Every core sees its own DTCM at 0x20000000,
 * so the same __stack_top gives each core a private interrupt stack.
 *
 * FLASH: vectors | code | rodata | .data image
 * SRAM:  .data | .bss | heap ->            (__heap_end = end of SRAM)
 * DTCM:  .dtcm (per core) | ... <- MSP (__stack_top)
 */

ENTRY(Reset_Handler)

MEMORY
{
    flash (rx)  : ORIGIN = 0x00400000, LENGTH = 8M
    sram  (rwx) : ORIGIN = 0x20400000, LENGTH = 768K
    dtcm  (rw)  : ORIGIN = 0x20000000, LENGTH = 64K
}

__stack_size = 4K;

SECTIONS
{
    /* VTOR alignment: 256 vectors -> 1 KB */
    .isr_vector : ALIGN(1024)
    {
        KEEP(*(.isr_vector))
    } >flash

    .text :
    {
        *(.text .text.*)
        *(.rodata .rodata.*)
        KEEP(*(.init))
        KEEP(*(.fini))
        . = ALIGN(4);
    } >flash

    .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } >flash
    .ARM.exidx :
    {
        __exidx_start = .;
        *(.ARM.exidx* .gnu.linkonce.armexidx.*)
        __exidx_end = .;
    } >flash

    .preinit_array :
    {
        PROVIDE_HIDDEN(__preinit_array_start = .);
        KEEP(*(.preinit_array*))
        PROVIDE_HIDDEN(__preinit_array_end = .);
    } >flash

    .init_array :
    {
        PROVIDE_HIDDEN(__init_array_start = .);
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array*))
        PROVIDE_HIDDEN(__init_array_end = .);
    } >flash

    .fini_array :
    {
        PROVIDE_HIDDEN(__fini_array_start = .);
        KEEP(*(SORT(.fini_array.*)))
        KEEP(*(.fini_array*))
        PROVIDE_HIDDEN(__fini_array_end = .);
    } >flash

    _sidata = LOADADDR(.data);

    .data : ALIGN(8)
    {
        _sdata = .;
        *(.data .data.*)
        . = ALIGN(8);
        _edata = .;
    } >sram AT>flash

    .bss (NOLOAD) : ALIGN(8)
    {
        _sbss = .;
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(8);
        _ebss = .;
    } >sram

    /* Heap for _sbrk() */
    PROVIDE(_end = .);
    PROVIDE(end = .);
    __heap_end = ORIGIN(sram) + LENGTH(sram);

    /* Per-core data: each core initialises its own copy */
    .dtcm (NOLOAD) : ALIGN(8)
    {
        _sdtcm = .;
        *(.dtcm .dtcm.*)
        . = ALIGN(4);
        _edtcm = .;
    } >dtcm

    __stack_top = ORIGIN(dtcm) + LENGTH(dtcm);
    ASSERT(ADDR(.dtcm) + SIZEOF(.dtcm) <= __stack_top - __stack_size, "DTCM overflow: per-core data collides with the stack")
}
