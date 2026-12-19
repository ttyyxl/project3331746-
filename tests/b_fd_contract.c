/* Host-only counters for opaque provider references. No filesystem or I/O. */
#include <assert.h>
#include <kernel/fd.h>
#include <kernel/fs.h>
#include <uapi/errno.h>

struct file { int refs; };
struct inode { int refs; };
static int locked;
void spin_lock(struct spinlock *l) { assert(l && !locked); locked = 1; }
void spin_unlock(struct spinlock *l) { assert(l && locked); locked = 0; }
void file_get(struct file *f) { assert(locked && f->refs > 0); ++f->refs; }
void file_put(struct file *f) { assert(!locked && f->refs > 0); --f->refs; }
void inode_get(struct inode *i) { assert(i->refs > 0); ++i->refs; }
void inode_put(struct inode *i) { assert(!locked && i->refs > 0); --i->refs; }

int main(void)
{
    struct inode cwd = {1};
    struct proc p = {.cwd = &cwd}, child = {.state = EMBRYO};
    struct file a = {1}, b = {1};
    int slot = fd_reserve(&p);
    assert(slot == 0 && !fd_get(&p, slot) && fd_inherit(&p, &child) == -EBUSY);
    assert(fd_publish(&p, slot, NULL) == -EINVAL);
    fd_cancel(&p, slot);
    assert(!p.fd_reserved && fd_publish(&p, slot, &a) == -EINVAL);
    assert(fd_reserve(&p) == slot && fd_publish(&p, slot, &a) == 0);
    struct file *held = NULL;
    assert(!p.fd_reserved && fd_remove(&p, slot, &held) == 0 && held == &a);
    int pair[2];
    assert(fd_reserve_pair(&p, pair) == 0);
    assert(!fd_get(&p, 0) && fd_inherit(&p, &child) == -EBUSY);
    assert(fd_publish_pair(&p, pair, &a, &a) == -EINVAL);
    fd_cancel_pair(&p, pair);
    assert(!p.fd_reserved && fd_reserve_pair(&p, pair) == 0);
    assert(fd_publish_pair(&p, pair, &a, &b) == 0);
    assert(fd_dup(&p, 0) == 2 && a.refs == 2);
    fd_fail_slot = 1;
    assert(fd_inherit(&p, &child) == -ENOMEM);
    fd_rollback(&child);
    assert(fd_check_capacity(&child) == 0);
    assert(cwd.refs == 1 && a.refs == 2 && b.refs == 1);
    fd_fail_slot = -1;
    assert(fd_inherit(&p, &child) == 0 && child.cwd == &cwd);
    assert(fd_close(&p, 0) == 0 && fd_close(&p, 0) == -EBADF);
    assert(fd_dup(&p, 2) == 0);
    fd_rollback(&p);
    assert(child.fds[0] == &a && a.refs == 2 && b.refs == 1 && cwd.refs == 1);
    for (int i = 3; i < NOFILE; ++i) assert(fd_dup(&child, 0) == i);
    assert(fd_check_capacity(&child) == -EMFILE);
    assert(fd_dup(&child, 0) == -EMFILE && a.refs == NOFILE - 1);
    fd_rollback(&child);
    assert(fd_check_capacity(&child) == 0);
    assert(!a.refs && !b.refs && !cwd.refs && !locked);
    return 0;
}
