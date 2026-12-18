#include <kernel/proc.h>
#include <kernel/mm.h>
#include <kernel/uart.h>
#include <kernel/panic.h>

extern int __real_proc_exec_commit(struct aspace *, struct aspace **);
int __wrap_proc_exec_commit(struct aspace *next, struct aspace **old)
{
    uint64_t expected = as_user_bytes(next);
    int result = __real_proc_exec_commit(next,old);
    if (!result) {
        struct procinfo_v1 row;
        if (!expected || proc_snapshot(&row,1) != 1 ||
            row.pid != proc_pid(proc_current()) || row.user_bytes != expected)
            panic("B46 exec snapshot");
        uart_puts("B46 exec snapshot checked\n");
    }
    return result;
}
