#ifdef B_C_FS_MOUNT
#include <kernel/fd.h>
#include <kernel/fs.h>
#include <kernel/console.h>
#include <kernel/sync.h>
#include <kernel/uart.h>
#endif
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

#ifdef B_C_FS_MOUNT
/*
 * B-owned SYS_OPEN adapter.  C owns path lookup and file construction;
 * B only copies the user path, requests a C-owned file object, and installs
 * that reference into the current process FD table.
 * Reserve the FD before creation or truncation can change the disk.
 */
static int64_t sys_open(uint64_t user_path, uint64_t raw_flags)
{
    struct proc *p = proc_current();
    if (!p || !p->aspace || !p->cwd)
        return -EINVAL;
    if (raw_flags > UINT32_MAX)
        return -EINVAL;

    uint32_t flags = (uint32_t)raw_flags;
    const uint32_t allowed = 3u | O_CREATE | O_TRUNC;
    if (flags & ~allowed)
        return -EINVAL;

    uint32_t access = flags & 3u;
    if (access == 3u || ((flags & O_TRUNC) && access == O_RDONLY))
        return -EINVAL;

    char path[128];
    int err = copyinstr(p->aspace, path, user_path, sizeof(path));
    if (err)
        return err;
    if (!path[0])
        return -EINVAL;

    size_t component = 0;
    for (size_t i = 0; path[i]; ++i) {
        component = path[i] == '/' ? 0 : component + 1;
        if (component > 27) return -ENAMETOOLONG;
    }
    int fd = fd_reserve_one(p);
    if (fd < 0) return fd;
    struct file *f = NULL;
    err = fs_open_flags(p->cwd, path, flags, &f);
    if (!err && !f) err = -EIO;
    if (!err) {
        int result = fd_commit_one(p, fd, f);
        if (result >= 0) return result;
        err = result;
    }
    if (f) file_put(f);
    int cancel[2] = {fd, -1};
    fd_cancel_pair(p, cancel);
    return err;
}

static int64_t sys_mutate(uint64_t addr, int remove)
{
    struct proc *p = proc_current();
    char path[128];
    if (!p || !p->aspace || !p->cwd) return -EINVAL;
    int rc = copyinstr(p->aspace, path, addr, sizeof(path));
    if (rc) return rc;
    return remove ? fs_unlink_at(p->cwd, path) : fs_mkdir_at(p->cwd, path);
}
static int64_t sys_stat(uint64_t fd, uint64_t addr)
{
    struct proc *p = proc_current();
    if (!p || !p->aspace || fd >= NOFILE) return -EBADF;
    struct file *f = fd_get(p, fd);
    if (!f) return -EBADF;
    struct stat_v1 st;
    int rc = file_stat(f, &st);
    file_put(f);
    return rc ? rc : copyout(p->aspace, addr, &st, sizeof(st));
}
static int64_t sys_dents(uint64_t fd, uint64_t addr, uint64_t cap)
{
    struct proc *p = proc_current();
    if (!p || !p->aspace || fd >= NOFILE) return -EBADF;
    struct file *f = fd_get(p, fd);
    if (!f) return -EBADF;
    if (!cap) { file_put(f); return 0; }
    size_t count = cap > PAGE_SIZE / sizeof(struct dirent_v1) ?
        PAGE_SIZE / sizeof(struct dirent_v1) : cap;
    int rc = uaccess_check(p->aspace, addr, count * sizeof(struct dirent_v1), U_WRITE);
    if (rc) { file_put(f); return rc; }
    struct dirent_v1 *rows = page_alloc();
    if (!rows) { file_put(f); return -ENOMEM; }
    ssize_t n = file_getdents(f, rows, count);
    if (n > 0) {
        rc = copyout(p->aspace, addr, rows, (size_t)n * sizeof(*rows));
        if (rc) n = rc;
    }
    page_free(rows);
    file_put(f);
    return n;
}
static int64_t sys_fsstat(uint64_t addr)
{
    struct proc *p = proc_current();
    if (!p || !p->aspace) return -EINVAL;
    struct fsstat_v1 st = {0};
    fs_stats(&st);
    if (st.version != UAPI_VERSION || st.size != sizeof(st))
        return -EIO;
    return copyout(p->aspace, addr, &st, sizeof(st));
}

static int64_t sys_pipe(uint64_t user_fds)
{
    struct proc *p = proc_current();
    if (!p || !p->aspace) return -EINVAL;

    /* Validate the complete output before allocating or publishing resources. */
    int err = uaccess_check(p->aspace, user_fds,
                            2 * sizeof(int32_t), U_WRITE);
    if (err) return err;

    int fds[2];
    err = fd_reserve_pair(p, fds);
    if (err) return err;

    struct file *read_end = NULL, *write_end = NULL;
    err = pipe_create(&read_end, &write_end);
    if (err) {
        fd_cancel_pair(p, fds);
        return err;
    }

    int32_t result_fds[2] = { fds[0], fds[1] };
    err = copyout(p->aspace, user_fds, result_fds, sizeof(result_fds));
    if (err) {
        file_put(read_end);
        file_put(write_end);
        fd_cancel_pair(p, fds);
        return err;
    }

    /* Reservations make this an all-or-nothing publication. */
    err = fd_publish_pair(p, fds, read_end, write_end);
    if (err) {
        file_put(read_end);
        file_put(write_end);
        fd_cancel_pair(p, fds);
        return err;
    }
    return 0;
}

static int64_t sys_io(uint64_t fd, uint64_t addr, uint64_t n, bool writing)
{
    struct proc *p = proc_current();
    if (!p || !p->aspace || fd >= NOFILE) return -EBADF;
    struct file *f = fd_get(p, (int)fd);
    if (!f) return -EBADF;
    /* fd_get has released the FD lock. Console handles user copying and
     * may sleep, so do not hold filesystem or FD locks here. */
    if (f->type == FILE_TYPE_CONSOLE) {
        int result = writing ? console_write(f, (const void *)(uintptr_t)addr, n)
                             : console_read(f, (void *)(uintptr_t)addr, n);
        file_put(f);
        return result;
    }
    int err = 0;
    size_t done = 0;
    void *buf = NULL;
    struct mutex *request = NULL;
    // Validate access direction even on zero-length requests. V1 guarantees
    // no offset or blocking side effect for a zero byte transfer.
    {
        char dummy;
        err = writing ? file_write(f, &dummy, 0) : file_read(f, &dummy, 0);
        if (err || !n) goto out;
    }
    if (n > INT64_MAX) {
        err = -EINVAL;
        goto out;
    }
    err = uaccess_check(p->aspace, addr, n, writing ? U_READ : U_WRITE);
    if (err) goto out;
    if (f->type == FILE_TYPE_REG) {
        /* V1 has 128 contiguous file slots. Serialize dup/fork users across
         * the entire syscall, including reads that move the same offset.
         * C takes its own I/O lock separately for each transfer. */
        static struct mutex requests[128];
        request = &requests[((uintptr_t)f / sizeof(*f)) % 128];
        mutex_lock(request);
        if (writing && (n > FS_MAX_BYTES || f->offset > FS_MAX_BYTES - n)) {
            err = -EFBIG;
            goto out;
        }
    }
    buf = page_alloc();
    if (!buf) {
        err = -ENOMEM;
        goto out;
    }
    while (done < n) {
        size_t len = n - done > 2048 ? 2048 : n - done;
        if (writing) {
            err = copyin(p->aspace, buf, addr + done, len);
            if (err) break;
        }
        ssize_t r = writing ? file_write(f, buf, len) : file_read(f, buf, len);
        if (r <= 0) {
            err = r;
            break;
        }
        if (!writing && copyout(p->aspace, addr + done, buf, r)) {
            if (request) mutex_unlock(request);
            page_free(buf);
            file_put(f);
            uart_puts("read: validated mapping lost\n");
            proc_fault(1);
        }
        done += r;
        if ((size_t)r < len) break;
    }
out:
    if (request) mutex_unlock(request);
    if (buf) page_free(buf);
    file_put(f);
    return done ? (int64_t)done : err;
}
#endif

static int64_t sys_ps(uint64_t dst, uint64_t cap)
{
    struct proc *p = proc_current();
    if (!p || !p->aspace)
        return -EINVAL;
    if (!cap)
        return 0;
    if (cap > SIZE_MAX / sizeof(struct procinfo_v1))
        return -EOVERFLOW;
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
#ifdef B_C_FS_MOUNT
        {
            extern int proc_exec_path(uint64_t, uint64_t);
            int result = proc_exec_path(tf->a0, tf->a1);
            if (!result) return; /* The old trapframe has been released. */
            tf->a0 = (uint64_t)(int64_t)result;
        }
#else
        tf->a0 = enosys;
#endif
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
#ifdef B_C_FS_MOUNT
        tf->a0 = (uint64_t)sys_open(tf->a0, tf->a1);
#else
        tf->a0 = enosys;
#endif
        break;
    case SYS_READ:
    case SYS_WRITE:
#ifdef B_C_FS_MOUNT
        tf->a0 = sys_io(tf->a0, tf->a1, tf->a2, tf->a7 == SYS_WRITE);
#else
        tf->a0 = enosys;
#endif
        break;
    case SYS_CLOSE:
    case SYS_DUP:
#ifdef B_C_FS_MOUNT
        if (tf->a0 >= NOFILE)
            tf->a0 = (uint64_t)(int64_t)-EBADF;
        else
            tf->a0 = (uint64_t)(int64_t)(tf->a7 == SYS_CLOSE ?
                fd_close(proc_current(), (int)tf->a0) :
                fd_dup(proc_current(), (int)tf->a0));
#else
        tf->a0 = enosys;
#endif
        break;
    case SYS_PIPE:
#ifdef B_C_FS_MOUNT
        tf->a0 = (uint64_t)sys_pipe(tf->a0);
#else
        tf->a0 = enosys;
#endif
        break;
    case SYS_MKDIR:
#ifdef B_C_FS_MOUNT
        tf->a0 = (uint64_t)sys_mutate(tf->a0, 0);
#else
        tf->a0 = enosys;
#endif
        break;
    case SYS_UNLINK:
#ifdef B_C_FS_MOUNT
        tf->a0 = (uint64_t)sys_mutate(tf->a0, 1);
#else
        tf->a0 = enosys;
#endif
        break;
    case SYS_CHDIR:
#ifdef B_C_FS_MOUNT
        {
            struct proc *p = proc_current();
            if (p == NULL || p->aspace == NULL) {
                tf->a0 = (uint64_t)(int64_t)-EINVAL;
                break;
            }
            char path[128];
            int rc = copyinstr(p->aspace, path, tf->a0, sizeof path);
            tf->a0 = rc ? (uint64_t)(int64_t)rc :
                           (uint64_t)(int64_t)proc_chdir(p, path);
        }
#else
        tf->a0 = enosys;
#endif
        break;
    case SYS_FSTAT:
#ifdef B_C_FS_MOUNT
        tf->a0 = (uint64_t)sys_stat(tf->a0, tf->a1);
#else
        tf->a0 = enosys;
#endif
        break;
    case SYS_GETDENTS:
#ifdef B_C_FS_MOUNT
        tf->a0 = (uint64_t)sys_dents(tf->a0, tf->a1, tf->a2);
#else
        tf->a0 = enosys;
#endif
        break;
    case SYS_MEMINFO:
        tf->a0 = (uint64_t)sys_meminfo(tf->a0);
        break;
    case SYS_PS:
        tf->a0 = (uint64_t)sys_ps(tf->a0, tf->a1);
        break;
    case SYS_FSSTAT:
#ifdef B_C_FS_MOUNT
        tf->a0 = (uint64_t)sys_fsstat(tf->a0);
#else
        tf->a0 = enosys;
#endif
        break;
    default:
        /* Unknown syscall numbers also return -ENOSYS. */
        tf->a0 = enosys;
        break;
    }
}
