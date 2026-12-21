/* Flat user program, loaded by the kernel at USER_BASE (see userbin.h). */
ENTRY(_start)

SECTIONS
{
    . = 0xB0000000;
    _image_start = .;

    .header : {
        LONG(0x5855454D)                        /* USER_MAGIC */
        LONG(_start)                            /* entry point */
        LONG(_file_end - _image_start)          /* bytes stored in the file */
        LONG(_mem_end - _image_start)           /* bytes in memory (with bss) */
    }

    .text   : { *(.text._start) *(.text .text.*) }
    .rodata : { *(.rodata .rodata.*) }
    /* Start writable sections on a separate page from executable code. */
    _ro_end = .;
    . = ALIGN(4096);
    .data   : { *(.data .data.*) }
    /* objcopy omits trailing alignment when there is no initialized data. */
    _file_end = SIZEOF(.data) ? . : _ro_end;

    .bss    : { *(.bss .bss.*) *(COMMON) }
    _mem_end = .;

    /DISCARD/ : { *(.eh_frame) *(.note*) *(.comment) }
}
