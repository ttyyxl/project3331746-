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

/* A wrapper does not imply that the kernel backend is available. */
int exec(const char *path, char *const argv[]);
int open(const char *path, int flags);
ssize_t read(int fd, void *buf, size_t n);
ssize_t write(int fd, const void *buf, size_t n);
int pipe(int fds[2]);
int mkdir(const char *path);
int unlink(const char *path);
int chdir(const char *path);
int fstat(int fd, struct stat_v1 *out);
ssize_t getdents(int fd, struct dirent_v1 *out, size_t cap);
int fsstat(struct fsstat_v1 *out);

ssize_t sh_read(int fd, void *buf, size_t count);
ssize_t sh_write(int fd, const void *buf, size_t count);
int dup(int fd);
int close(int fd);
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
