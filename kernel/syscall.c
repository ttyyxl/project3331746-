#ifdef B_C_FS_MOUNT
#include <kernel/fd.h>
#include <kernel/exec.h>
#include <kernel/fs.h>
#ifdef B_FS_V1
#include "console_io_b.h"
#endif
#include <kernel/pipe.h>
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
 *
 * Reserve the descriptor before C may create or truncate a file.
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
#ifndef B_FS_V1
    if (flags & (O_CREATE | O_TRUNC))
        return -ENOTSUP;
#endif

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
    struct file *f = NULL;
#ifdef B_FS_V1
    int fd = fd_reserve(p);
    if (fd < 0) return fd;
    err = fs_open(p->cwd, path, flags, &f);
    if (err || !f) {
        fd_cancel(p, fd);
        return err ? err : -EIO;
    }
    err = fd_publish(p, fd, f);
    if (err) {
        fd_cancel(p, fd);
        file_put(f);
        return err;
    }
    return fd;
#else
    uint32_t mode = access == O_RDONLY ? FS_FILE_READ :
                    access == O_WRONLY ? FS_FILE_WRITE :
                    (FS_FILE_READ | FS_FILE_WRITE);
    err = fs_open_at(p->cwd, path, mode, &f);
    if (err)
        return err;
    if (!f)
        return -EIO;

    int fd = fd_install(p, f);
    if (fd < 0) {
        file_put(f);
        return fd;
    }
    return fd;
#endif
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
#ifdef B_FS_V1
    /* Console owns user copying and may sleep. fd_get has released the
     * table lock; retain only the file reference across the call. */
    if (f->type == FILE_TYPE_CONSOLE) {
        int result = b_console_io(f, writing, addr, n);
        file_put(f);
        return result;
    }
#endif
    int err = 0;
    size_t done = 0;
    void *buf = NULL;
#ifdef B_FS_V1
    struct mutex *request = NULL;
#endif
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
#ifdef B_FS_V1
    if (writing && f->type == FILE_TYPE_REG && n > FS_MAX_BYTES) {
        err = -EFBIG;
        goto out;
    }
#endif
    err = uaccess_check(p->aspace, addr, n, writing ? U_READ : U_WRITE);
    if (err) goto out;
#ifdef B_FS_V1
    if (f->type == FILE_TYPE_REG) {
        /* C locks one file_read/file_write at a time. Keep dup/fork users of
         * the same file together across the size check and all chunks.
         * The 128 contiguous V1 file slots map to distinct sleeping locks. */
        static struct mutex requests[128];
        request = &requests[((uintptr_t)f / sizeof(*f)) % 128];
        mutex_lock(request);
        if (writing && f->offset > FS_MAX_BYTES - n) {
            err = -EFBIG;
            goto out;
        }
    }
#endif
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
        if (r > (ssize_t)len) {
            err = -EIO;
            break;
        }
        if (r <= 0) {
            err = r;
            break;
        }
        if (!writing && copyout(p->aspace, addr + done, buf, r)) {
#ifdef B_FS_V1
            if (request) mutex_unlock(request);
#endif
            page_free(buf);
            file_put(f);
            uart_puts("read: validated mapping lost\n");
            proc_fault(1);
        }
        done += r;
        if ((size_t)r < len) break;
    }
out:
#ifdef B_FS_V1
    if (request) mutex_unlock(request);
#endif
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

#ifdef B_FS_V1
/* V1 directories have at most 64 slots. Precheck the requested range
 * before advancing the shared directory cursor. */
static int64_t metadata(uint64_t fd, uint64_t dst, uint64_t cap, bool listing)
{
    if (listing && !cap) return 0;
    struct proc *p = proc_current();
    if (!p || !p->aspace || fd >= NOFILE) return -EBADF;
    struct file *f = fd_get(p, fd);
    if (!f) return -EBADF;
    int64_t rc = -EOVERFLOW;
    if (listing && cap > SIZE_MAX / sizeof(struct dirent_v1)) goto out;
    size_t bytes = listing ? cap*sizeof(struct dirent_v1) : sizeof(struct stat_v1);
    rc = uaccess_check(p->aspace, dst, bytes, U_WRITE);
    if (rc) goto out;
    if (!listing) {
        struct stat_v1 st = {0};
        rc = file_stat(f, &st);
        if (!rc) {
            st.version = UAPI_VERSION;
            st.reserved = 0;
            rc = copyout(p->aspace, dst, &st, sizeof(st));
        }
    } else {
        size_t limit = cap < 64 ? cap : 64;
        struct dirent_v1 *items = page_alloc();
        if (!items) { rc = -ENOMEM; goto out; }
        rc = file_getdents(f, items, limit);
        if (rc > (int64_t)limit) rc = -EIO;
        for (int64_t i=0; i<rc; ++i) {
            items[i].reserved = 0;
            unsigned n = 0;
            while (n<sizeof(items[i].name) && items[i].name[n]) ++n;
            if (n==sizeof(items[i].name)) { rc = -EIO; break; }
            while (n<sizeof(items[i].name)) items[i].name[n++] = 0;
        }
        if (rc>0 && copyout(p->aspace,dst,items,rc*sizeof(*items))) {
            page_free(items);
            file_put(f);
            uart_puts("getdents: validated mapping lost\n");
            proc_fault(1);
        }
        page_free(items);
    }
out:
    file_put(f);
    return rc;
}

/* The ELF loader consumes contiguous bytes. Serialize one bounded staging
 * area with a sleeping mutex, never the process or FD table spinlock. */
static int disk_exec(uint64_t path_ptr, uint64_t argv)
{
    static unsigned char image[69632] __attribute__((aligned(8)));
    static struct mutex lock = {.lk={.name="exec"}, .name="exec"};
    struct proc *p = proc_current();
    char path[128];
    if (!p || !p->cwd || !p->aspace) return -EINVAL;
    int rc = copyinstr(p->aspace,path,path_ptr,sizeof(path));
    if (rc || !path[0]) return rc ? rc : -EINVAL;
    mutex_lock(&lock);
    struct inode *ip = NULL;
    rc = fs_exec_open(p->cwd,path,&ip);
    if (!rc && !ip) rc = -EIO;
    if (!rc) {
        size_t n = 0;
        while (n < sizeof(image)) {
            size_t chunk = sizeof(image)-n < 2048 ? sizeof(image)-n : 2048;
            ssize_t got = fs_pread(ip,image+n,chunk,n);
            if (!got) break;
            if (got<0 || got>(ssize_t)chunk) { rc = got<0 ? (int)got : -EIO; break; }
            n += got;
        }
        fs_exec_close(ip);
        if (!rc) rc = n ? proc_exec_image(image,n,argv) : -ENOEXEC;
    }
    mutex_unlock(&lock);
    return rc;
}
#endif

/*
 * A's trap layer calls this after a user ecall and is responsible for
 * tf->epc += 4.  The dispatcher only writes tf->a0; it must not modify epc.
 * On a successful exec, the new program's register/entry state must not be
 * overwritten by this dispatcher.
 */
#ifdef B_WORKLOAD
#include "workload.h"
static void dispatch_inner(struct trapframe *tf);
void syscall_dispatch(struct trapframe *tf)
{
    if (!tf) panic("missing syscall frame");
    b_observe(tf, dispatch_inner);
}
static void dispatch_inner(struct trapframe *tf)
#else
void syscall_dispatch(struct trapframe *tf)
#endif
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
#elif defined(B_FS_V1)
        {
            int rc = disk_exec(tf->a0, tf->a1);
            if (!rc) return;
            tf->a0 = (uint64_t)(int64_t)rc;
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
    case SYS_UNLINK:
#ifdef B_FS_V1
    {
        struct proc *p = proc_current();
        char path[128];
        int err = !p || !p->aspace || !p->cwd ? -EINVAL :
            copyinstr(p->aspace, path, tf->a0, sizeof(path));
        if (!err && !path[0])
            err = -EINVAL;
        if (!err)
            err = tf->a7 == SYS_MKDIR ? fs_mkdir(p->cwd, path) : fs_unlink(p->cwd, path);
        tf->a0 = (uint64_t)(int64_t)err;
    }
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
    case SYS_GETDENTS:
#ifdef B_FS_V1
        tf->a0 = metadata(tf->a0, tf->a1, tf->a2, tf->a7 == SYS_GETDENTS);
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
#ifdef B_FS_V1
    {
        struct proc *p = proc_current();
        struct fsstat_v1 snapshot = {0};
        if (!p || !p->aspace) {
            tf->a0 = (uint64_t)(int64_t)-EINVAL;
            break;
        }
        fs_stats(&snapshot);
        if (snapshot.version != UAPI_VERSION || snapshot.size != sizeof(snapshot)) {
            tf->a0 = (uint64_t)(int64_t)-EIO;
            break;
        }
        tf->a0 = (uint64_t)(int64_t)copyout(p->aspace, tf->a0, &snapshot, sizeof(snapshot));
    }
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
