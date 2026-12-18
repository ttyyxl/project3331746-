#include <uapi/syscall.h>
.section .text
.option push
.option norvc
.balign 4
.globl user_probe_start
.globl user_probe_end
user_probe_start:
#ifdef TEST_PROC_USER_TIMER
    li s0, 0
1:
    addi s0, s0, 1
    j 1b
#endif

#ifdef TEST_PROC_USER_FAULT
    .word 0xffffffff
#endif

    li a7, 85
    li a0, 42
    ecall
    li a7, SYS_GETPID
    ecall
    li a7, SYS_UPTIME
    ecall
1:
    j 1b
user_probe_end:
.option pop
