#ifndef B_CONTRACT_CONSOLE_H
#define B_CONTRACT_CONSOLE_H
#include <stddef.h>
#include <stdint.h>
struct file;
int file_new_console(uint32_t mode, struct file **out);
int console_read(struct file *, void *user_buffer, size_t n);
int console_write(struct file *, const void *user_buffer, size_t n);
#endif
