#ifndef LITHEOS_KERNEL_INIT_H
#define LITHEOS_KERNEL_INIT_H
#include <stddef.h>
#include <kernel/proc.h>
/* Boot-only construction, before timer delivery or scheduler start.
 * Success publishes one process; failure releases all owned resources. */
int init_spawn_image(const void *image, size_t length, struct proc **out);
void init_boot_start(void);
void init_boot_ecall(struct proc *p, const struct trapframe *tf);
#endif
