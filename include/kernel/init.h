#ifndef LITHEOS_KERNEL_INIT_H
#define LITHEOS_KERNEL_INIT_H

#include <stdint.h>

/* Build and publish the embedded first user process. Requires proc_init(). */
void init_boot_start(void);

/* Phase-3 serial acceptance trace for the first user process. */
void init_process_exit_trace(int32_t status);

#endif /* LITHEOS_KERNEL_INIT_H */
