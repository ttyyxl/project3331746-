#include <kernel/proc.h>
#include "proc_internal.h"
#include <kernel/syscall.h>
#include <kernel/panic.h>
#include <uapi/errno.h>
#include <kernel/mm.h>
#include <kernel/uaccess.h>

_Static_assert(NPROC * sizeof(struct procinfo_v1) <= PAGE_SIZE,
               "snapshot must fit in one scratch page");

/* Keep the process list off the single-page kernel stack. */
static int64_t sys_ps(uint64_t dst, uint64_t cap)
{
    struct proc *p = proc_current();
    if (!p || !p->aspace)
        return -EINVAL;
    if (!cap)
        return 0;
    struct procinfo_v1 *buf = page_alloc();
    if (!buf)
        return -ENOMEM;
    size_t n = proc_snapshot(buf, cap > NPROC ? NPROC : (size_t)cap);
    int err = copyout(p->aspace, dst, buf, n * sizeof(*buf));
    page_free(buf);
    return err ? err : (int64_t)n;
}

/*
 * A's trap layer calls this after a user ecall and is responsible for
 * tf->epc += 4.  The dispatcher only writes tf->a0; it must not modify epc.
 * On a successful exec, the new program's register/entry state must not be
 * overwritten by this dispatcher.
 */
void syscall_dispatch(struct trapframe *tf)
{
    const uint64_t enosys = (uint64_t)(int64_t)-ENOSYS;

    if (tf == NULL)
        panic("syscall_dispatch: null trapframe");

    switch (tf->a7) {
    case SYS_FORK:
        tf->a0 = (uint64_t)(int64_t)proc_fork();
        break;
    case SYS_EXIT:
        /* Transfer to B's non-returning exit path. User-mode lifecycle
         * integration remains dependent on the complete trap/exec path. */
        proc_exit((int32_t)tf->a0);
    case SYS_WAIT:
        tf->a0 = (uint64_t)(int64_t)proc_wait(tf->a0);
        break;
    case SYS_EXEC:
        /* 4: exec - v0.2 must preserve the new program's registers/entry */
        tf->a0 = enosys;
        break;
    case SYS_GETPID: {
        struct proc *current = proc_current();
        if (current == NULL)
            tf->a0 = (uint64_t)(int64_t)-EAGAIN;
        else
            tf->a0 = (uint64_t)(int64_t)proc_pid(current);
        break;
    }
    case SYS_SLEEP:
        tf->a0 = (uint64_t)(int64_t)proc_sleep_ticks(tf->a0);
        break;
    case SYS_SBRK:
        /* 7: sbrk - TODO: v0.2 */
        tf->a0 = enosys;
        break;
    case SYS_UPTIME:
        tf->a0 = proc_uptime_ticks();
        break;
    case SYS_OPEN:
        /* 9: open - TODO: v0.2 */
        tf->a0 = enosys;
        break;
    case SYS_READ:
        /* 10: read - TODO: v0.2 */
        tf->a0 = enosys;
        break;
    case SYS_WRITE:
        /* 11: write - TODO: v0.2 */
        tf->a0 = enosys;
        break;
    case SYS_CLOSE:
        /* 12: close - TODO: v0.2 */
        tf->a0 = enosys;
        break;
    case SYS_DUP:
        /* 13: dup - TODO: v0.2 */
        tf->a0 = enosys;
        break;
    case SYS_PIPE:
        /* 14: pipe - TODO: v0.2 */
        tf->a0 = enosys;
        break;
    case SYS_MKDIR:
        /* 15: mkdir - TODO: v0.2 */
        tf->a0 = enosys;
        break;
    case SYS_UNLINK:
        /* 16: unlink - TODO: v0.2 */
        tf->a0 = enosys;
        break;
    case SYS_CHDIR:
        /* 17: chdir - TODO: v0.2 */
        tf->a0 = enosys;
        break;
    case SYS_FSTAT:
        /* 18: fstat - TODO: v0.2 */
        tf->a0 = enosys;
        break;
    case SYS_GETDENTS:
        /* 19: getdents - TODO: v0.2 */
        tf->a0 = enosys;
        break;
    case SYS_MEMINFO:
        /* 20: meminfo - TODO: v0.2 */
        tf->a0 = enosys;
        break;
    case SYS_PS:
        tf->a0 = (uint64_t)sys_ps(tf->a0, tf->a1);
        break;
    case SYS_FSSTAT:
        /* 22: fsstat - TODO: v0.2 */
        tf->a0 = enosys;
        break;
    default:
        /* Unknown syscall numbers also return -ENOSYS. */
        tf->a0 = enosys;
        break;
    }
}
