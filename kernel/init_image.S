#ifndef INIT_ELF_PATH
#error INIT_ELF_PATH must name the built user ELF
#endif
    .section .rodata.init_elf, "a", @progbits
    .balign 8
    .globl init_elf_start, init_elf_end
init_elf_start:
    .incbin INIT_ELF_PATH
init_elf_end:
    .section .note.GNU-stack, "", @progbits
