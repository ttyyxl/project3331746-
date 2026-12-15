#ifndef EXEC_TARGET_ELF_PATH
#error EXEC_TARGET_ELF_PATH must name the Exec probe target ELF
#endif

    .section .rodata.exec_target, "a", @progbits
    .balign 8
    .globl exec_target_elf_start, exec_target_elf_end
exec_target_elf_start:
    .incbin EXEC_TARGET_ELF_PATH
exec_target_elf_end:
    .section .note.GNU-stack, "", @progbits
