OUTPUT_ARCH(riscv)
ENTRY(_start)

PHDRS
{
    text PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}

SECTIONS
{
    . = 0x1000;
    .text : {
        KEEP(*(.text.entry))
        *(.text .text.*)
        *(.rodata .rodata.* .srodata .srodata.*)
    } :text

    . = ALIGN(0x1000);
    .data : {
        __global_pointer$ = . + 0x800;
        *(.data .data.* .sdata .sdata.*)
        /* Keep the RW load segment valid even for text-only programs. */
        BYTE(0)
    } :data
    .bss (NOLOAD) : {
        *(.bss .bss.* .sbss .sbss.*)
        *(COMMON)
    } :data
    . = ALIGN(16);
    _end = .;

    ASSERT(_end <= 0x3fffb000, "init overlaps user stack guard")
    /DISCARD/ : { *(.comment .eh_frame .eh_frame.* .note.GNU-stack) }
}
