/* Compile-only declarations for the B consumer tests. */
#ifndef LITHEOS_CONSOLE_H
#define LITHEOS_CONSOLE_H
#include <kernel/fs.h>
int file_new_console(uint32_t, struct file **);
int console_read(struct file *, void *, size_t);
int console_write(struct file *, const void *, size_t);
#endif
