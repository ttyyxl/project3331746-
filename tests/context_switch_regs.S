.section .text
.option push
.option norvc
.balign 4
.globl context_switch_probe
.type context_switch_probe, @function
context_switch_probe:
    addi sp, sp, -128
    sd ra, 0(sp)
    sd s0, 8(sp)
    sd s1, 16(sp)
    sd s2, 24(sp)
    sd s3, 32(sp)
    sd s4, 40(sp)
    sd s5, 48(sp)
    sd s6, 56(sp)
    sd s7, 64(sp)
    sd s8, 72(sp)
    sd s9, 80(sp)
    sd s10, 88(sp)
    sd s11, 96(sp)
    sd a2, 104(sp)
    sd sp, 112(sp)
    addi s0, a2, 0
    addi s1, a2, 1
    addi s2, a2, 2
    addi s3, a2, 3
    addi s4, a2, 4
    addi s5, a2, 5
    addi s6, a2, 6
    addi s7, a2, 7
    addi s8, a2, 8
    addi s9, a2, 9
    addi s10, a2, 10
    addi s11, a2, 11
    call arch_context_switch
    ld t0, 112(sp)
    bne sp, t0, 1f
    ld t0, 104(sp)
    addi t1, t0, 0
    bne s0, t1, 1f
    addi t1, t0, 1
    bne s1, t1, 1f
    addi t1, t0, 2
    bne s2, t1, 1f
    addi t1, t0, 3
    bne s3, t1, 1f
    addi t1, t0, 4
    bne s4, t1, 1f
    addi t1, t0, 5
    bne s5, t1, 1f
    addi t1, t0, 6
    bne s6, t1, 1f
    addi t1, t0, 7
    bne s7, t1, 1f
    addi t1, t0, 8
    bne s8, t1, 1f
    addi t1, t0, 9
    bne s9, t1, 1f
    addi t1, t0, 10
    bne s10, t1, 1f
    addi t1, t0, 11
    bne s11, t1, 1f
    li a0, 0
    j 2f
1:
    li a0, 1
2:
    ld s0, 8(sp)
    ld s1, 16(sp)
    ld s2, 24(sp)
    ld s3, 32(sp)
    ld s4, 40(sp)
    ld s5, 48(sp)
    ld s6, 56(sp)
    ld s7, 64(sp)
    ld s8, 72(sp)
    ld s9, 80(sp)
    ld s10, 88(sp)
    ld s11, 96(sp)
    ld ra, 0(sp)
    addi sp, sp, 128
    ret
.size context_switch_probe, .-context_switch_probe
.option pop
