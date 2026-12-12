#include <kernel/proc.h>
#include <kernel/syscall.h>
#include <kernel/panic.h>
#include <uapi/errno.h>

#include "proc_internal.h"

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
        /* 1: fork - TODO: v0.2 */
        tf->a0 = enosys;
        break;
    case SYS_EXIT:
        /* Transfer to B's non-returning exit path. User-mode lifecycle
         * integration remains dependent on the complete trap/exec path. */
        proc_exit((int32_t)tf->a0);
    case SYS_WAIT:
        /* 3: wait - TODO: v0.2 */
        tf->a0 = enosys;
        break;
    case SYS_EXEC:
        /* 4: exec - v0.2 must preserve the new program's registers/entry */
        tf->a0 = enosys;
        break;
    case SYS_GETPID: {
        /* No runnable process exists in this v0.1 skeleton. */
        struct proc *current = proc_current();
        if (current == NULL)
            tf->a0 = (uint64_t)(int64_t)-EAGAIN;
        else
            tf->a0 = (uint64_t)(int64_t)proc_pid(current);
        break;
    }
    case SYS_SLEEP:
        /* 6: sleep - TODO: v0.2 */
        tf->a0 = enosys;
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
        /* 21: ps - TODO: v0.2 */
        tf->a0 = enosys;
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
