OUTPUT_ARCH(riscv)
ENTRY(_start)

SECTIONS
{
    . = 0x80200000;
    kernel_start = .;

    .text : {
        text_start = .;
        KEEP(*(.text.entry))
        . = ALIGN(4096);
        trampoline_page_start = .;
        KEEP(*(.text.trampoline))
        . = trampoline_page_start + 4096;
        trampoline_page_end = .;
        *(.text .text.*)
        . = ALIGN(4096);
        text_end = .;
    }

    .rodata : {
        rodata_start = .;
        *(.rodata .rodata.*)
        *(.srodata .srodata.*)
        . = ALIGN(4096);
        rodata_end = .;
    }

    .data : {
        data_start = .;
        PROVIDE(__global_pointer$ = . + 0x800);
        *(.sdata .sdata.*)
        *(.data .data.*)
        . = ALIGN(4096);
        data_end = .;
    }

    .bss (NOLOAD) : {
        __bss_start = .;
        *(.sbss .sbss.*)
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(4096);
        __bss_end = .;
    }

    kernel_end = .;

    /DISCARD/ : {
        *(.eh_frame .eh_frame.*)
        *(.comment)
    }
}

ASSERT((kernel_start % 4096) == 0, "kernel start not aligned")
ASSERT((text_end % 4096) == 0, "text end not aligned")
ASSERT((rodata_end % 4096) == 0, "rodata end not aligned")
ASSERT((data_end % 4096) == 0, "data end not aligned")
ASSERT((kernel_end % 4096) == 0, "kernel end not aligned")
ASSERT(kernel_end < 0x87000000, "kernel exceeds early memory limit")

ASSERT(trampoline_start == trampoline_page_start,
       "trampoline entry not page aligned")
ASSERT((trampoline_page_end - trampoline_page_start) == 4096,
       "trampoline must occupy exactly one page")
ASSERT(trampoline_end <= trampoline_page_end,
       "trampoline code exceeds reserved page")
