#include <kernel/panic.h>
#include <kernel/proc.h>
#include <kernel/sync.h>
#ifdef B_PHASE3
extern void proc_mutex_account(struct proc *, bool);
#endif

/*
 * B's sleeping mutex.  The embedded spinlock protects only the short state
 * transition; a contending process sleeps on the mutex address and therefore
 * does not busy-wait while another process owns it.
 *
 * Contract: mutex objects are initialized before publication, remain alive
 * while locked/waited upon, and are unlocked only by their logical owner.
 * A nonzero locked word stores the positive PID. No layout change.
 */
void mutex_init(struct mutex *m, const char *name)
{
    if (m == NULL)
        panic("mutex_init: null mutex");
    spin_init(&m->lk, name);
    m->locked = 0;
    m->name = name;
}

void mutex_lock(struct mutex *m)
{
    if (m == NULL)
        panic("mutex_lock: null mutex");

    spin_lock(&m->lk);
    struct proc *owner = proc_current();
    if (!owner || owner->pid <= 0 || m->locked == owner->pid)
        panic("mutex: invalid owner or recursive acquisition");
    while (m->locked != 0)
        proc_sleep(m, &m->lk);
#ifdef B_PHASE3
    proc_mutex_account(owner, true);
#endif
    m->locked = owner->pid;
    spin_unlock(&m->lk);
}

void mutex_unlock(struct mutex *m)
{
    if (m == NULL)
        panic("mutex_unlock: null mutex");

    spin_lock(&m->lk);
    if (m->locked == 0)
        panic("mutex_unlock: mutex is not locked");
    struct proc *owner = proc_current();
    if (!owner || m->locked != owner->pid)
        panic("mutex: not owner");
#ifdef B_PHASE3
    proc_mutex_account(owner, false);
#endif
    m->locked = 0;
    proc_wakeup(m);
    spin_unlock(&m->lk);
}
