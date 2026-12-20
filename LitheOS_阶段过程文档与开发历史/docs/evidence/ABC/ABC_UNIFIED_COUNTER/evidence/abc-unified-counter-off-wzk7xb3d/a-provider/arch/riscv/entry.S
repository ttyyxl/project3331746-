.section .text.entry
.globl _start
_start:
    # OpenSBI: a0 = hart ID, a1 = DTB address.
    csrw sie, zero
    csrci sstatus, 2

    .option push
    .option norelax
    la gp, __global_pointer$
    .option pop

    # Clear BSS before using its stack.
    la t0, __bss_start
    la t1, __bss_end
1:
    bgeu t0, t1, 2f
    sd zero, 0(t0)
    addi t0, t0, 8
    j 1b
2:
    la sp, boot_stack_top
    call kernel_main
3:
    wfi
    j 3b

.section .bss.stack, "aw", @nobits
.balign 16
boot_stack:
    .skip 16384
boot_stack_top:
