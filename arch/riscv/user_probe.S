.section .rodata.user_probe, "a"
.balign 4
.globl user_probe_start
.globl user_probe_end
user_probe_start:
#ifdef TEST_USER_TIMER
    .word 0x00140413  # addi s0,s0,1
    .word 0xffdff06f  # jal zero,-4
#elif defined(TEST_USER_REGS)
    .word 0x00000073
    .word 0x00000073
    .word 0x0000006f
#elif defined(TEST_USER_KERNEL_READ)
    li t0, 0x80200000
    ld t1, 0(t0)
    ecall
#elif defined(TEST_USER_TRAPFRAME_READ)
    li t0, 0x3fffffe000
    ld t1, 0(t0)
    ecall
#else
    .word 0x02a00513
    .word 0x05500893
    .word 0x00000073
    .word 0x00150513
    .word 0x00000073
    .word 0x0000006f
#endif
user_probe_end:
