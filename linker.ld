ENTRY(start)

SECTIONS
{
    . = 0x100000;

    .text : {
        *(.multiboot)
        *(.text)
    }

    .rodata : { *(.rodata*) }
    /* Start writable sections on a separate page from executable code. */
    . = ALIGN(4096);
    .data   : { *(.data) }
    .bss    : { *(COMMON) *(.bss) }

    . = ALIGN(4096);
    kernel_end = .;
}
