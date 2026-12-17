#ifndef LITHEOS_USER_ULIB_H
#define LITHEOS_USER_ULIB_H

#include <stddef.h>
#include <stdint.h>

#include <uapi/abi.h>

/*
 * Minimal B-owned user runtime for the LitheOS V1 syscall ABI.
 *
 * Syscall errors are returned as negative values (for example, -EAGAIN).
 * This header intentionally does not provide errno global state or libc
 * compatibility beyond the small interfaces listed here.
 */

/* Frozen numbers. Returns -ENOSYS until the FD adapter is installed. */
ssize_t sh_read(int fd, void *buf, size_t count);
ssize_t sh_write(int fd, const void *buf, size_t count);
pid_t getpid(void);
pid_t fork(void);
pid_t wait(int *status);
int64_t sbrk(int64_t delta);
int sleep(uint64_t ticks);
uint64_t uptime(void);
ssize_t ps(struct procinfo_v1 *dst, size_t capacity);
int meminfo(struct meminfo_v1 *out);
_Noreturn void exit(int status);

#endif /* LITHEOS_USER_ULIB_H */
