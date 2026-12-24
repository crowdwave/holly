/* Linker script for the Cortex-M4F size build.  A generic 256 KiB flash /
 * 64 KiB RAM layout; only the section sizes matter for the report. */
MEMORY
{
    FLASH (rx)  : ORIGIN = 0x00000000, LENGTH = 256K   /* MPS2-AN386 code memory */
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 64K
}
ENTRY(Reset_Handler)
SECTIONS
{
    .isr_vector : { KEEP(*(.isr_vector)) } > FLASH
    .text : { *(.text .text.*) *(.rodata .rodata.*) . = ALIGN(4); } > FLASH
    .ARM.exidx : { *(.ARM.exidx*) } > FLASH
    _sidata = LOADADDR(.data);
    .data : { _sdata = .; *(.data .data.*) . = ALIGN(4); _edata = .; } > RAM AT > FLASH
    .bss : { _sbss = .; *(.bss .bss.*) *(COMMON) . = ALIGN(4); _ebss = .; } > RAM
    .stack (NOLOAD) : { . = ALIGN(8); _sstack = .; . += 4096; _estack = .; } > RAM
    /DISCARD/ : { *(.comment) *(.ARM.attributes) }
}
