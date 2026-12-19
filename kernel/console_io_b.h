#ifndef B_CONSOLE_IO_H
#define B_CONSOLE_IO_H
#include <stdbool.h>
#include <stdint.h>
struct file;
/* Caller holds a file reference and has released the FD table lock. */
int b_console_io(struct file *f, bool writing, uint64_t user_addr, uint64_t n);
#endif
