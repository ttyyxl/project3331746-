#ifndef LITHEOS_KERNEL_INIT_H
#define LITHEOS_KERNEL_INIT_H

#include <stddef.h>
#include <stdint.h>
#include <kernel/proc.h>

/*
 * Boot-only construction, before timer delivery or scheduler start.
 * Success publishes one process; failure releases all owned resources.
 */
int init_spawn_image(const void *image, size_t length, struct proc **out);
void init_boot_start(void);

/* Called by A's U-mode trap path before dispatching a user ecall. */
void init_boot_ecall(struct proc *p, const struct trapframe *tf);

/* P3-02 acceptance trace for the initial user process exit status. */
void init_process_exit_trace(int32_t status);

#endif /* LITHEOS_KERNEL_INIT_H */
