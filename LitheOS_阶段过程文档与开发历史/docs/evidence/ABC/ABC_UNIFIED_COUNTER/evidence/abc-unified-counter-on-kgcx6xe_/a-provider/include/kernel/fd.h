#ifndef LITHEOS_FD_H
#define LITHEOS_FD_H
#include <kernel/proc.h>
struct file;

// fd_get acquires a reference. fd_remove transfers the table reference.
// Both require a matching file_put after use.
struct file *fd_get(struct proc *p, int fd);
int fd_remove(struct proc *p, int fd, struct file **out);
#if defined(FD_LIFE_HOST)
extern int fd_fail_slot;
#endif
// Success consumes f. Failure leaves it with the caller.
int fd_check_capacity(struct proc *p);
/* Reserve before a filesystem operation that can modify disk state. */
int fd_reserve(struct proc *p);
void fd_cancel(struct proc *p, int fd);
int fd_publish(struct proc *p, int fd, struct file *f);
int fd_install(struct proc *p, struct file *f);
/* Install standard console FDs on an unpublished process. Failure removes
 * only references installed by this call. */
int fd_install_console(struct proc *p);
/* Reserve two invisible FD slots, then atomically publish both file refs. */
int fd_reserve_pair(struct proc *p, int out_fds[2]);
void fd_cancel_pair(struct proc *p, const int fds[2]);
int fd_publish_pair(struct proc *p, const int fds[2],
                    struct file *read_end, struct file *write_end);
int fd_reserve_one(struct proc *p);
int fd_commit_one(struct proc *p, int fd, struct file *f);
int fd_dup(struct proc *p, int fd);
int fd_close(struct proc *p, int fd);

int proc_init_cwd(struct proc *p);
int proc_chdir(struct proc *p, char *path);
struct fd_resources {
    struct inode *cwd;
    struct file *fds[NOFILE];
};
// Detach before publishing ZOMBIE. Release outside spinlocks.
void fd_detach(struct proc *p, struct fd_resources *out);
void fd_release(struct fd_resources *owned);
// Exclusive EMBRYO construction only. Roll back on inherit or publish failure.
int fd_inherit(struct proc *parent, struct proc *child);
void fd_rollback(struct proc *child);
#endif
