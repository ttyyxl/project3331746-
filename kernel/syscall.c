#include <kernel/proc.h>
#include "proc_internal.h"
#include <kernel/syscall.h>
#include <kernel/panic.h>
#include <uapi/errno.h>
#include <kernel/mm.h>
#include <kernel/uaccess.h>
#ifdef H2_BOOT
#include <kernel/init.h>
#endif
#ifdef H2_EXEC_PROBE
int exec_probe_sys_exec(struct trapframe *tf);
void exec_probe_before_exit(int status);
#endif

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
 * The address-space implementation owns heap mapping and rollback.  B only
 * exposes its existing resize contract through the frozen SYS_SBRK ABI.
 * The returned value is the previous break; errors remain negative errno.
 */
static int64_t sys_meminfo(uint64_t dst)
{
    struct proc *p = proc_current();
    if (p == NULL || proc_aspace(p) == NULL)
        return -EINVAL;

    struct meminfo_v1 snapshot;
    mem_stats(&snapshot);
    return copyout(proc_aspace(p), dst, &snapshot, sizeof(snapshot));
}

static int64_t sys_sbrk(int64_t delta)
{
    struct proc *p = proc_current();
    if (p == NULL)
        return -EAGAIN;

    struct aspace *as = proc_aspace(p);
    if (as == NULL)
        return -EINVAL;

    uint64_t old_brk = 0;
    int result = as_resize_heap(as, delta, &old_brk);
    return result != 0 ? (int64_t)result : (int64_t)old_brk;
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
#ifdef H2_BOOT
#ifndef H2_EXEC_PROBE
        init_process_exit_trace((int32_t)tf->a0);
#endif
#endif
#ifdef H2_EXEC_PROBE
        exec_probe_before_exit((int32_t)tf->a0);
#endif
        /* Exit never returns to the user TrapFrame. */
        proc_exit((int32_t)tf->a0);
    case SYS_WAIT:
        tf->a0 = (uint64_t)(int64_t)proc_wait(tf->a0);
        break;
    case SYS_EXEC:
#ifdef H2_EXEC_PROBE
        /* The test-only adapter maps fixed paths to embedded images. A return
         * value of 1 means proc_exec_image committed and freed the old tf; do
         * not write any result through that stale pointer. */
        {
            int result = exec_probe_sys_exec(tf);
            if (result == 1)
                return;
            tf->a0 = (uint64_t)(int64_t)result;
        }
#else
        /* Production disk-path exec awaits C's filesystem adapter. */
        tf->a0 = enosys;
#endif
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
        tf->a0 = (uint64_t)sys_sbrk((int64_t)tf->a0);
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
        tf->a0 = (uint64_t)sys_meminfo(tf->a0);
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
