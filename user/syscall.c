#include "ulib.h"

#include <uapi/syscall.h>

/*
 * LitheOS syscall ABI:
 *   a7 = syscall number
 *   a0-a5 = arguments
 *   a0 = return value
 *
 * The kernel preserves the other saved user registers.  The memory clobber
 * prevents the compiler from moving user-memory accesses across ecall.
 */
static int64_t syscall6(uint64_t number,
                        uint64_t arg0, uint64_t arg1, uint64_t arg2,
                        uint64_t arg3, uint64_t arg4, uint64_t arg5)
{
    register uint64_t a0 __asm__("a0") = arg0;
    register uint64_t a1 __asm__("a1") = arg1;
    register uint64_t a2 __asm__("a2") = arg2;
    register uint64_t a3 __asm__("a3") = arg3;
    register uint64_t a4 __asm__("a4") = arg4;
    register uint64_t a5 __asm__("a5") = arg5;
    register uint64_t a7 __asm__("a7") = number;

    __asm__ volatile(
        "ecall"
        : "+r"(a0)
        : "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a5), "r"(a7)
        : "memory"
    );

    return (int64_t)a0;
}

int exec(const char *path, char *const argv[])
{
    return (int)syscall6(SYS_EXEC, (uintptr_t)path, (uintptr_t)argv, 0, 0, 0, 0);
}

int open(const char *path, int flags)
{
    return (int)syscall6(SYS_OPEN, (uintptr_t)path, flags, 0, 0, 0, 0);
}

ssize_t read(int fd, void *buf, size_t n)
{
    return (ssize_t)syscall6(SYS_READ, fd, (uintptr_t)buf, n, 0, 0, 0);
}

ssize_t write(int fd, const void *buf, size_t n)
{
    return (ssize_t)syscall6(SYS_WRITE, fd, (uintptr_t)buf, n, 0, 0, 0);
}

int pipe(int fds[2])
{
    return (int)syscall6(SYS_PIPE, (uintptr_t)fds, 0, 0, 0, 0, 0);
}

int mkdir(const char *path)
{
    return (int)syscall6(SYS_MKDIR, (uintptr_t)path, 0, 0, 0, 0, 0);
}

int unlink(const char *path)
{
    return (int)syscall6(SYS_UNLINK, (uintptr_t)path, 0, 0, 0, 0, 0);
}

int chdir(const char *path)
{
    return (int)syscall6(SYS_CHDIR, (uintptr_t)path, 0, 0, 0, 0, 0);
}

int fstat(int fd, struct stat_v1 *out)
{
    return (int)syscall6(SYS_FSTAT, fd, (uintptr_t)out, 0, 0, 0, 0);
}

ssize_t getdents(int fd, struct dirent_v1 *out, size_t cap)
{
    return (ssize_t)syscall6(SYS_GETDENTS, fd, (uintptr_t)out, cap, 0, 0, 0);
}

int fsstat(struct fsstat_v1 *out)
{
    return (int)syscall6(SYS_FSSTAT, (uintptr_t)out, 0, 0, 0, 0, 0);
}

ssize_t sh_read(int fd, void *buf, size_t count)
{
    return (ssize_t)syscall6(SYS_READ, fd, (uintptr_t)buf, count, 0, 0, 0);
}

ssize_t sh_write(int fd, const void *buf, size_t count)
{
    return (ssize_t)syscall6(SYS_WRITE, fd, (uintptr_t)buf, count, 0, 0, 0);
}

int dup(int fd)
{
    return (int)syscall6(SYS_DUP, fd, 0, 0, 0, 0, 0);
}

int close(int fd)
{
    return (int)syscall6(SYS_CLOSE, fd, 0, 0, 0, 0, 0);
}

pid_t getpid(void)
{
    return (pid_t)syscall6(SYS_GETPID, 0, 0, 0, 0, 0, 0);
}

pid_t fork(void)
{
    return (pid_t)syscall6(SYS_FORK, 0, 0, 0, 0, 0, 0);
}

pid_t wait(int *status)
{
    return (pid_t)syscall6(SYS_WAIT, (uint64_t)(uintptr_t)status,
                           0, 0, 0, 0, 0);
}

int64_t sbrk(int64_t delta)
{
    return syscall6(SYS_SBRK, (uint64_t)delta, 0, 0, 0, 0, 0);
}

int sleep(uint64_t ticks)
{
    return (int)syscall6(SYS_SLEEP, ticks, 0, 0, 0, 0, 0);
}

uint64_t uptime(void)
{
    return (uint64_t)syscall6(SYS_UPTIME, 0, 0, 0, 0, 0, 0);
}

ssize_t ps(struct procinfo_v1 *dst, size_t capacity)
{
    return (ssize_t)syscall6(SYS_PS, (uint64_t)(uintptr_t)dst,
                             (uint64_t)capacity, 0, 0, 0, 0);
}

int meminfo(struct meminfo_v1 *out)
{
    return (int)syscall6(SYS_MEMINFO, (uint64_t)(uintptr_t)out,
                         0, 0, 0, 0, 0);
}

_Noreturn void exit(int status)
{
    (void)syscall6(SYS_EXIT, (uint64_t)(int64_t)status, 0, 0, 0, 0, 0);

    /* SYS_EXIT is specified not to return.  Trap if the kernel violates it. */
    __builtin_trap();
}

/* Compiler-generated aggregate copies in freestanding user programs. */
__attribute__((noinline, used, externally_visible, optimize("O0"))) void *memcpy(void *dst, const void *src, size_t n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
    return dst;
}
