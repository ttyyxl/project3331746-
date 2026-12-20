#ifndef LITHEOS_UAPI_SYSCALL_H
#define LITHEOS_UAPI_SYSCALL_H

/*
 * LitheOS V1 syscall numbers.
 *
 * User ABI: a7 = syscall number, a0-a5 = arguments, a0 = int64_t result.
 * These numbers are not Linux compatible.  Unknown numbers return -ENOSYS.
 */

#define SYS_FORK 1      /* int fork(void) */
#define SYS_EXIT 2      /* void exit(int status) */
#define SYS_WAIT 3      /* int wait(int *status) */
#define SYS_EXEC 4      /* int exec(const char *path, char *const argv[]) */
#define SYS_GETPID 5    /* int getpid(void) */
#define SYS_SLEEP 6     /* int sleep(uint64_t ticks) */
#define SYS_SBRK 7      /* int64_t sbrk(int64_t delta) */
#define SYS_UPTIME 8    /* uint64_t uptime(void) */
#define SYS_OPEN 9      /* int open(const char *path, int flags) */
#define SYS_READ 10     /* ssize_t read(int fd, void *buf, size_t n) */
#define SYS_WRITE 11    /* ssize_t write(int fd, const void *buf, size_t n) */
#define SYS_CLOSE 12    /* int close(int fd) */
#define SYS_DUP 13      /* int dup(int fd) */
#define SYS_PIPE 14     /* int pipe(int fds[2]) */
#define SYS_MKDIR 15    /* int mkdir(const char *path) */
#define SYS_UNLINK 16   /* int unlink(const char *path) */
#define SYS_CHDIR 17    /* int chdir(const char *path) */
#define SYS_FSTAT 18    /* int fstat(int fd, struct stat_v1 *out) */
#define SYS_GETDENTS 19 /* ssize_t getdents(int fd, struct dirent_v1 *out, size_t cap) */
#define SYS_MEMINFO 20  /* int meminfo(struct meminfo_v1 *out) */
#define SYS_PS 21       /* ssize_t ps(struct procinfo_v1 *out, size_t cap) */
#define SYS_FSSTAT 22   /* int fsstat(struct fsstat_v1 *out) */

#endif /* LITHEOS_UAPI_SYSCALL_H */
