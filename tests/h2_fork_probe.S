#include <uapi/syscall.h>
#include <uapi/errno.h>
.section .text
.option push
.option norvc
.option norelax
.balign 4
.globl fork_start, fork_end
fork_start:
    addi sp, sp, -32
    li s0, 123
    sd s0, 0(sp)
    li a7, SYS_GETPID
    ecall
    mv s1, a0
    li a7, SYS_FORK
    ecall
    beqz a0, child_path
    blez a0, failed
    mv s2, a0
    beq s2, s1, failed
    # Read-only code cannot receive status. Child must remain waitable.
    li a0, 0x1000
    li a7, SYS_WAIT
    ecall
    li t0, -EFAULT
    bne a0, t0, failed
    addi a0, sp, 8
    li a7, SYS_WAIT
    ecall
    bne a0, s2, failed
    lw t0, 8(sp)
#ifdef H2_CHILD_FAULT
    li t1, 258
#else
    mv t1, s2
#endif
    bne t0, t1, failed
    ld t0, 0(sp)
    bne t0, s0, failed
    li a0, 0
    li a7, SYS_WAIT
    ecall
    li t0, -ECHILD
    bne a0, t0, failed
    li a0, 77
    li a7, SYS_EXIT
    ecall
child_path:
    ld t0, 0(sp)
    bne t0, s0, failed
    li t0, 456
    sd t0, 0(sp)
    li a0, 3
    li a7, SYS_SLEEP
    ecall
    bnez a0, failed
    li a7, SYS_GETPID
    ecall
    beq a0, s1, failed
    blez a0, failed
#ifdef H2_CHILD_FAULT
    .word 0
#else
    li a7, SYS_EXIT
    ecall
#endif
failed:
    li a0, -99
    li a7, SYS_EXIT
    ecall
    j failed
fork_end:
.option pop
