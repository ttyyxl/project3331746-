    .section .text.entry, "ax", @progbits
    .globl _start
    .type _start, @function
_start:
    /* A's loader supplies argc/argv in a0/a1 and a 16-byte-aligned stack. */
    .option push
    .option norelax
    la gp, __global_pointer$
    .option pop
    call main
    /* main's result remains in a0 and is passed to the non-returning exit(). */
    call exit
    /* An unexpected return from exit is an ABI failure. */
    unimp
    .size _start, . - _start

    .section .note.GNU-stack, "", @progbits
