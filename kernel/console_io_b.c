#include <kernel/console.h>
#include <uapi/errno.h>
#include "console_io_b.h"

int b_console_io(struct file *f, bool writing, uint64_t user_addr, uint64_t n)
{
    if (n > INT64_MAX) return -EINVAL;
    return writing ? console_write(f, (const void *)(uintptr_t)user_addr, (size_t)n) :
                     console_read(f, (void *)(uintptr_t)user_addr, (size_t)n);
}
