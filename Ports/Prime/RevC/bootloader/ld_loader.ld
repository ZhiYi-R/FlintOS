/*
 * Linker script for HP Prime Rev.C Stage-2 Loader (Samsung S3C2416, 32 MiB DDR).
 * Loaded at 0x31C00000 by stock BXCBOOT0 (padded to exact 1 MiB BXCBOOT0 boot slot).
 * Leaves 0x30000000..0x31BFFFFF (28 MiB) completely free for Stage-3 FLINTOS.ROM,
 * and stays below Stage-3 stacks (0x31EE0000..0x31EFFFFF) and BXCBOOT0's uncached
 * window (0x31F00000..0x31FFFFFF, active MMU table 0x31FF8000, vectors 0x31FFFF00).
 */
OUTPUT_FORMAT("elf32-littlearm", "elf32-bigarm", "elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(_start)

MEMORY
{
    loader (rwx) : ORIGIN = 0x31C00000, LENGTH = 0x00100000  /* 1 MiB code+rodata+data */
    bssram (rwx) : ORIGIN = 0x31D00000, LENGTH = 0x001C0000  /* 1.75 MiB .bss */
}

PHDRS
{
    load PT_LOAD FLAGS(7);
}

SECTIONS
{
    . = 0x31C00000;

    .preamble : ALIGN(4)
    {
        KEEP(*(.preamble))
    } >loader :load

    .startup : ALIGN(8)
    {
        KEEP(*(.startup))
    } >loader :load

    .text : ALIGN(8)
    {
        *(.text .text.* .stub .gnu.linkonce.t.*)
        *(.glue_7t) *(.glue_7)
    } >loader :load

    .rodata : ALIGN(8)
    {
        *(.rodata .rodata.* .gnu.linkonce.r.*)
    } >loader :load

    .ARM.extab : ALIGN(4)
    {
        *(.ARM.extab* .gnu.linkonce.armextab.*)
    } >loader :load

    .ARM.exidx : ALIGN(4)
    {
        __exidx_start = .;
        *(.ARM.exidx* .gnu.linkonce.armexidx.*)
        __exidx_end = .;
    } >loader :load

    .preinit_array : ALIGN(4)
    {
        PROVIDE_HIDDEN(__preinit_array_start = .);
        KEEP(*(.preinit_array*))
        PROVIDE_HIDDEN(__preinit_array_end = .);
    } >loader :load

    .init_array : ALIGN(4)
    {
        PROVIDE_HIDDEN(__init_array_start = .);
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array*))
        PROVIDE_HIDDEN(__init_array_end = .);
    } >loader :load

    .fini_array : ALIGN(4)
    {
        PROVIDE_HIDDEN(__fini_array_start = .);
        KEEP(*(SORT(.fini_array.*)))
        KEEP(*(.fini_array*))
        PROVIDE_HIDDEN(__fini_array_end = .);
    } >loader :load

    .data : ALIGN(8)
    {
        *(.data .data.* .gnu.linkonce.d.*)
    } >loader :load

    __loader_image_size = (LOADADDR(.data) + SIZEOF(.data)) - 0x31C00000;
    ASSERT(__loader_image_size <= 0x00100000, "Stage-2 loader exceeds 1 MiB slot")

    . = ORIGIN(bssram);
    __bss_start = .;
    .bss (NOLOAD) : ALIGN(8)
    {
        *(.bss .bss.* .gnu.linkonce.b.*)
        *(COMMON)
        . = ALIGN(8);
    } >bssram
    __bss_end = .;
    ASSERT(__bss_end <= 0x31EC0000, "Stage-2 loader BSS overflows stack")

    __loader_stack_top = 0x31EDFFF8;
}
