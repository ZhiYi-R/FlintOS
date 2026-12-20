/*
 * Linker script for HP Prime Rev.C (Samsung S3C2416XH-40, 32 MiB DDR).
 * Loaded at 0x30000000 by stock BXCBOOT0; 0x31EE0000..0x31EFFFFF reserved
 * for cached mode stacks below BXCBOOT0's uncached 0x31F00000..0x31FFFFFF window
 * (active MMU table at 0x31FF8000..0x31FFBFFF, relocated vectors at 0x31FFFF00).
 */
OUTPUT_FORMAT("elf32-littlearm", "elf32-bigarm", "elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(_start)

MEMORY
{
    dram (rwx) : ORIGIN = 0x30000000, LENGTH = 0x01EE0000  /* 30.875 MiB */
}

PHDRS
{
    load PT_LOAD FLAGS(7);
}

SECTIONS
{
    . = 0x30000000;

    .preamble : ALIGN(4)
    {
        KEEP(*(.preamble))
    } >dram :load

    .startup : ALIGN(8)
    {
        KEEP(*(.startup))
    } >dram :load

    .text : ALIGN(8)
    {
        *(.text .text.* .stub .gnu.linkonce.t.*)
        *(.glue_7t) *(.glue_7)
    } >dram :load

    .rodata : ALIGN(8)
    {
        *(.rodata .rodata.* .gnu.linkonce.r.*)
    } >dram :load

    .ARM.extab : ALIGN(4)
    {
        *(.ARM.extab* .gnu.linkonce.armextab.*)
    } >dram :load

    .ARM.exidx : ALIGN(4)
    {
        __exidx_start = .;
        *(.ARM.exidx* .gnu.linkonce.armexidx.*)
        __exidx_end = .;
    } >dram :load

    .preinit_array : ALIGN(4)
    {
        PROVIDE_HIDDEN(__preinit_array_start = .);
        KEEP(*(.preinit_array*))
        PROVIDE_HIDDEN(__preinit_array_end = .);
    } >dram :load

    .init_array : ALIGN(4)
    {
        PROVIDE_HIDDEN(__init_array_start = .);
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array*))
        PROVIDE_HIDDEN(__init_array_end = .);
    } >dram :load

    .fini_array : ALIGN(4)
    {
        PROVIDE_HIDDEN(__fini_array_start = .);
        KEEP(*(SORT(.fini_array.*)))
        KEEP(*(.fini_array*))
        PROVIDE_HIDDEN(__fini_array_end = .);
    } >dram :load

    .data : ALIGN(8)
    {
        *(.data .data.* .gnu.linkonce.d.*)
    } >dram :load

    __prime_rom_size = (LOADADDR(.data) + SIZEOF(.data)) - 0x30000000;

    . = ALIGN(8);
    __bss_start = .;
    .bss (NOLOAD) : ALIGN(8)
    {
        *(.bss .bss.* .gnu.linkonce.b.*)
        *(COMMON)
        . = ALIGN(8);
    } >dram
    __bss_end = .;

    . = ALIGN(16);
    __HEAP_START = .;
    __HEAP_END = ORIGIN(dram) + LENGTH(dram);
}
