#ifndef LITHEOS_KERNEL_SYSCALL_H
#define LITHEOS_KERNEL_SYSCALL_H

#include <stdint.h>

#include <uapi/syscall.h>

struct trapframe;

/*
 * B01 freezes this declaration and call convention.  v0.1 provides basic
 * dispatch only, not a completed syscall/lifecycle implementation.
 * Called by A's trap layer after a user ecall.
 * - syscall number is tf->a7
 * - arguments are tf->a0..tf->a5
 * - return value is written to tf->a0 and interpreted as int64_t
 * - unknown syscall numbers return -ENOSYS
 * - A increments tf->epc by 4; this function must never modify tf->epc
 *
 * On a successful exec, the new program's registers and entry state must be
 * preserved; the dispatcher must not overwrite them.  exit does not return.
 */
void syscall_dispatch(struct trapframe *tf);

#endif /* LITHEOS_KERNEL_SYSCALL_H */
