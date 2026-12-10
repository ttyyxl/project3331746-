#include <uapi/syscall.h>

    .section .text.entry, "ax", @progbits
    .globl _start
    .type _start, @function
_start:
    /* A's future loader supplies a mapped, 16-byte-aligned user stack.
     * Keep argc/argv in a0/a1 intact while initializing gp. */
    .option push
    .option norelax
    la gp, __global_pointer$
    .option pop
    call main
    /* main's int result is the exit status.  Exit must not return. */
    li a7, SYS_EXIT
    ecall
    /* An unexpected return is an ABI failure, never a successful exit. */
    unimp
    .size _start, . - _start

    .section .note.GNU-stack, "", @progbits
