.section .text
.option push
.option norvc
.option norelax
.balign 4
.globl h2_start, h2_loop, h2_end
h2_start:
    addi sp, sp, -16
    sd s0, 0(sp)
    li a7, 5
    ecall
    bne a0, s0, 1f
    li a0, 0
    ecall
    bne a0, s0, 1f
    li s2, 0
h2_loop:
    ld t0, 0(sp)
    bne t0, s0, 1f
    bne a0, s0, 1f
    addi s2, s2, 1
    j h2_loop
1:
    .word 0
h2_end:
.option pop
