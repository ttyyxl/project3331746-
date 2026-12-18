/* Linked into the isolated verification INIT only. */
#include <ulib.h>
extern int __real_shell_guest(void);

static uint64_t own_bytes(void)
{
    struct procinfo_v1 rows[4];
    int pid = getpid();
    ssize_t n = ps(rows, 4);
    for (ssize_t i = 0; i < n; ++i)
        if (rows[i].pid == pid) return rows[i].user_bytes;
    return 0;
}

int __wrap_shell_guest(void)
{
    uint64_t bytes = own_bytes();
    int64_t base = sbrk(0);
    if (!bytes || bytes % 4096 || base <= 0 || base % 4096) return 10;
    if (sbrk(4097) != base || own_bytes() != bytes + 8192) return 11;
    int child = fork();
    if (!child) {
        if (own_bytes() != bytes + 8192 || sbrk(-4097) != base+4097 ||
            own_bytes() != bytes) exit(13);
        exit(0);
    }
    int status = -1;
    if (child < 0 || wait(&status) != child || status ||
        own_bytes() != bytes + 8192 || sbrk(-4097) != base+4097 ||
        own_bytes() != bytes) return 12;
    return __real_shell_guest();
}
