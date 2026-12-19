#include <kernel/fd.h>
#include <kernel/fs.h>
#include <kernel/proc.h>
#include <uapi/errno.h>
#include <uapi/abi.h>

static int free_slot(struct proc *p)
{
    if (!p) return -EINVAL;
    for (int i = 0; i < NOFILE; ++i)
        if (!p->fds[i] && !(p->fd_reserved & (uint16_t)(1u << i))) return i;
    return -EMFILE;
}

static struct spinlock fd_lock = { .name = "fd" };
_Static_assert(NOFILE <= 16, "fd_reserved bitmap must cover every FD slot");

struct file *fd_get(struct proc *p, int fd)
{
    if (!p || fd < 0 || fd >= NOFILE) return NULL;
    spin_lock(&fd_lock);
    struct file *f = p->fds[fd];
    if (f) file_get(f);
    spin_unlock(&fd_lock);
    return f;
}

int fd_check_capacity(struct proc *p)
{
    spin_lock(&fd_lock);
    int slot = free_slot(p);
    spin_unlock(&fd_lock);
    return slot < 0 ? slot : 0;
}

int fd_install(struct proc *p, struct file *f)
{
    if (!f) return -EBADF;
    spin_lock(&fd_lock);
    int slot = free_slot(p);
    if (slot >= 0) p->fds[slot] = f;
    spin_unlock(&fd_lock);
    return slot;
}

int fd_reserve(struct proc *p)
{
    spin_lock(&fd_lock);
    int fd = free_slot(p);
    if (fd >= 0) p->fd_reserved |= (uint16_t)(1u << fd);
    spin_unlock(&fd_lock);
    return fd;
}

void fd_cancel(struct proc *p, int fd)
{
    if (!p || fd < 0 || fd >= NOFILE) return;
    spin_lock(&fd_lock);
    p->fd_reserved &= (uint16_t)~(1u << fd);
    spin_unlock(&fd_lock);
}

int fd_publish(struct proc *p, int fd, struct file *f)
{
    if (!p || !f || fd < 0 || fd >= NOFILE) return -EINVAL;
    uint16_t bit = (uint16_t)(1u << fd);
    spin_lock(&fd_lock);
    bool valid = (p->fd_reserved & bit) && !p->fds[fd];
    if (valid) {
        p->fds[fd] = f;
        p->fd_reserved &= (uint16_t)~bit;
    }
    spin_unlock(&fd_lock);
    return valid ? 0 : -EINVAL;
}

#if defined(B_FS_V1) || defined(B_C_LEGACY_TEST)
extern int file_new_console(uint32_t mode, struct file **out);
int fd_install_console(struct proc *p)
{
    if (!p || p->state != EMBRYO) return -EINVAL;
    /* Construction owns the unpublished process exclusively. */
    for (int i = 0; i < 3; ++i)
        if (p->fds[i] || (p->fd_reserved & (uint16_t)(1u << i)))
            return -EBUSY;
    int installed = 0, rc = 0;
    for (; installed < 3; ++installed) {
        struct file *f = NULL;
        rc = file_new_console(installed ? O_RDWR : O_RDONLY, &f);
        if (rc) break;
        if (!f) { rc = -EIO; break; }
        int slot = fd_install(p, f);
        if (slot != installed) {
            if (slot >= 0) fd_close(p, slot);
            else file_put(f);
            rc = slot < 0 ? slot : -EIO;
            break;
        }
    }
    if (rc) while (installed) fd_close(p, --installed);
    return rc;
}
#endif

int fd_remove(struct proc *p, int fd, struct file **out)
{
    if (!out) return -EINVAL;
    *out = NULL;
    if (!p || fd < 0 || fd >= NOFILE) return -EBADF;
    spin_lock(&fd_lock);
    *out = p->fds[fd];
    p->fds[fd] = NULL;
    spin_unlock(&fd_lock);
    return *out ? 0 : -EBADF;
}


int fd_reserve_pair(struct proc *p, int out_fds[2])
{
    if (!p || !out_fds) return -EINVAL;
    out_fds[0] = out_fds[1] = -1;
    spin_lock(&fd_lock);
    int first = -1, second = -1;
    for (int i = 0; i < NOFILE; ++i) {
        if (p->fds[i] || (p->fd_reserved & (uint16_t)(1u << i)))
            continue;
        if (first < 0) first = i;
        else { second = i; break; }
    }
    if (second >= 0) {
        p->fd_reserved |= (uint16_t)(1u << first);
        p->fd_reserved |= (uint16_t)(1u << second);
        out_fds[0] = first;
        out_fds[1] = second;
    }
    spin_unlock(&fd_lock);
    return second >= 0 ? 0 : -EMFILE;
}

void fd_cancel_pair(struct proc *p, const int fds[2])
{
    if (!p || !fds) return;
    spin_lock(&fd_lock);
    for (int i = 0; i < 2; ++i) {
        int fd = fds[i];
        if (fd >= 0 && fd < NOFILE)
            p->fd_reserved &= (uint16_t)~(1u << fd);
    }
    spin_unlock(&fd_lock);
}

int fd_publish_pair(struct proc *p, const int fds[2],
                    struct file *read_end, struct file *write_end)
{
    if (!p || !fds || !read_end || !write_end || read_end == write_end ||
        fds[0] < 0 || fds[0] >= NOFILE ||
        fds[1] < 0 || fds[1] >= NOFILE || fds[0] == fds[1])
        return -EINVAL;
    uint16_t mask = (uint16_t)((1u << fds[0]) | (1u << fds[1]));
    spin_lock(&fd_lock);
    bool valid = (p->fd_reserved & mask) == mask &&
                 p->fds[fds[0]] == NULL && p->fds[fds[1]] == NULL;
    if (valid) {
        p->fds[fds[0]] = read_end;
        p->fds[fds[1]] = write_end;
        p->fd_reserved &= (uint16_t)~mask;
    }
    spin_unlock(&fd_lock);
    return valid ? 0 : -EINVAL;
}

int fd_dup(struct proc *p, int fd)
{
    struct file *f = fd_get(p, fd);
    if (!f) return -EBADF;
    int slot = fd_install(p, f);
    if (slot < 0) file_put(f);
    return slot;
}

int fd_close(struct proc *p, int fd)
{
    struct file *f;
    int err = fd_remove(p, fd, &f);
    if (!err) file_put(f);
    return err;
}

int proc_init_cwd(struct proc *p)
{
    if (!p || p->state != EMBRYO || p->cwd) return -EINVAL;
#ifdef B_FS_V1
    struct inode *root = NULL;
    int rc = fs_lookup_dir(NULL, "/", &root);
    if (rc) return rc;
    if (!root) return -EIO;
#else
    struct inode *root = fs_root();
    if (!root || !fs_isdir(root)) return -EIO;
    inode_get(root);
#endif
    p->cwd = root;
    return 0;
}

int proc_chdir(struct proc *p, char *path)
{
    if (!p || !p->cwd || !path || !*path) return -EINVAL;
    unsigned component = 0;
    for (unsigned i = 0; path[i]; ++i) {
        component = path[i] == '/' ? 0 : component + 1;
        if (i >= 127 || component > 27) return -ENAMETOOLONG;
    }
#ifdef B_FS_V1
    struct inode *next = NULL;
    int rc = fs_lookup_dir(p->cwd, path, &next);
    if (rc) return rc;
    if (!next) return -EIO;
#else
    char *end = path;
    while (*end == '/') ++end;
    char name[28];
    struct inode *next = *end ? namei_at(p->cwd, path, NULL, name) : fs_root();
    if (!*end && next) inode_get(next);
    if (!next) return -ENOENT;
    if (!fs_isdir(next)) {
        inode_put(next);
        return -ENOTDIR;
    }
#endif
    struct inode *old = p->cwd;
    p->cwd = next;
    inode_put(old);
    return 0;
}

void fd_detach(struct proc *p, struct fd_resources *out)
{
    spin_lock(&fd_lock);
    /* A process can exit only at a syscall boundary; no reservation may survive. */
    p->fd_reserved = 0;
    out->cwd = p->cwd;
    p->cwd = NULL;
    for (int i = 0; i < NOFILE; ++i) {
        out->fds[i] = p->fds[i];
        p->fds[i] = NULL;
    }
    spin_unlock(&fd_lock);
}

void fd_release(struct fd_resources *owned)
{
    for (int i = 0; i < NOFILE; ++i)
        if (owned->fds[i]) file_put(owned->fds[i]);
    if (owned->cwd) inode_put(owned->cwd);
}

void fd_rollback(struct proc *child)
{
    struct fd_resources owned;
    fd_detach(child, &owned);
    fd_release(&owned);
}

#if defined(FD_LIFE_HOST)
int fd_fail_slot = -1;
#endif

// The unpublished child doubles as a journal of acquired references.
// On any error the constructor calls fd_rollback before releasing its PCB.
int fd_inherit(struct proc *parent, struct proc *child)
{
    if (!parent || !child || child->state != EMBRYO || child->cwd ||
        child->fd_reserved) return -EINVAL;
    for (int i = 0; i < NOFILE; ++i)
        if (child->fds[i]) return -EINVAL;
    if (parent->fd_reserved) return -EBUSY;
    if (parent->cwd) {
        inode_get(parent->cwd);
        child->cwd = parent->cwd;
    }
    for (int i = 0; i < NOFILE; ++i) {
#if defined(FD_LIFE_HOST)
        if (i == fd_fail_slot) return -ENOMEM;
#endif
        child->fds[i] = fd_get(parent, i);
    }
    return 0;
}

int fd_reserve_one(struct proc *p)
{
    return fd_reserve(p);
}
int fd_commit_one(struct proc *p, int fd, struct file *f)
{
    int rc = fd_publish(p, fd, f);
    return rc ? rc : fd;
}
