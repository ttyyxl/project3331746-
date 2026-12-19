/* Entry checks data beyond the eighth disk block and zero-filled BSS. */
#include <uapi/syscall.h>
.section .text
.globl _start
_start:
    li t0, 1
    bne a0, t0, fail
    li t0, 0x4000
    li t1, 0
    li t2, 296
1:
    lbu t3, 0(t0)
    andi t4, t1, 255
    bne t3, t4, fail
    addi t0, t0, 1
    addi t1, t1, 1
    bltu t1, t2, 1b
    li t2, 0x5000
2:
    lbu t3, 0(t0)
    bnez t3, fail
    addi t0, t0, 1
    bltu t0, t2, 2b
    li a0, 1
    la a1, success
    li a2, 19
    li a7, SYS_WRITE
    ecall
    li t0, 19
    bne a0, t0, fail
    li a0, 0
    j done
fail:
    li a0, 1
    la a1, failure
    li a2, 19
    li a7, SYS_WRITE
    ecall
    li a0, 1
done:
    li a7, SYS_EXIT
    ecall
    unimp
success: .ascii "B410_ELF12584_PASS\n"
failure: .ascii "B410_ELF12584_FAIL\n"
